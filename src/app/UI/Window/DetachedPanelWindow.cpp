#include "DetachedPanelWindow.h"

#include "EditorWorkspaceHost.h"
#include "MainWindow.h"
#include "Modules/Import/ExternalFileClassifier.h"
#include <lite/Support/ObjectContext.h>
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TitleBarSections.h"
#include "UI/Views/MainTitleBar/SystemWindowButton.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QMouseEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <QWKWidgets/widgetwindowagent.h>

namespace {
    // A detached panel is an editing surface, not a compact tool palette.
    constexpr int kMinimumWindowWidth = 960;
} // namespace

DetachedPanelWindow::DetachedPanelWindow(MainWindow *mainWindow, const bool useNativeFrame)
    : Window(nullptr, Qt::Window), m_mainWindow(mainWindow),
      m_useNativeFrame(useNativeFrame) {
    ObjectContext::bind(this);
    setProperty("dsProjectWindow", QVariant::fromValue<QObject *>(mainWindow));
#ifdef Q_OS_MAC
    if (!m_useNativeFrame) {
        // Match the main window: the native traffic lights share our title bar,
        // without Cocoa's safe-area padding reserving another row above it.
        setWindowFlag(Qt::ExpandedClientAreaHint, true);
        setWindowFlag(Qt::NoTitleBarBackgroundHint, true);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
    }
#endif
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);
    setProperty(EditorShortcutUtils::kEditorWindowProperty, true);
    refreshWindowTitle();
    if (mainWindow) {
        connect(mainWindow, &QWidget::windowTitleChanged, this,
                [this] { refreshWindowTitle(); });
    }

    buildChrome(mainWindow, useNativeFrame);

    setMinimumWidth(kMinimumWindowWidth);
    ThemeManager::instance()->addStyleRoot(this);
}

DetachedPanelWindow::~DetachedPanelWindow() {
    m_titleBar->attachQuickPresentation(nullptr);
    ThemeManager::instance()->removeStyleRoot(this);
    delete m_agent;
}

void DetachedPanelWindow::buildChrome(MainWindow *mainWindow, const bool useNativeFrame) {
    m_menuView = new MainMenuView(mainWindow);
    m_titleBar =
        new MainTitleBar(m_menuView, this, TitleBarSections::forDetachedPanel(useNativeFrame));

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins({});
    rootLayout->setSpacing(0);
    m_workspace = new EditorWorkspaceHost(this);
    m_workspace->setTitle(m_titleBar);
    m_workspace->setFocusPolicy(Qt::StrongFocus);
    rootLayout->addWidget(m_workspace);
    m_titleBar->attachQuickPresentation(m_workspace->titlePane(), m_workspace);
}

void DetachedPanelWindow::setupWindowAgent() {
    m_agent = new QWK::WidgetWindowAgent(this);
    m_agent->setup(this);
    m_agent->setTitleBar(m_titleBar);
    if (m_titleBar->minimizeButton()) {
        using Role = SystemWindowButton::Role;
        m_agent->setSystemButton(QWK::WindowAgentBase::Minimize,
                                 m_titleBar->widgetSystemHitRegion(Role::Minimize));
        m_agent->setSystemButton(QWK::WindowAgentBase::Maximize,
                                 m_titleBar->widgetSystemHitRegion(Role::Maximize));
        m_agent->setSystemButton(QWK::WindowAgentBase::Close,
                                 m_titleBar->widgetSystemHitRegion(Role::Close));

        connect(m_titleBar, &MainTitleBar::minimizeTriggered, this, &QWidget::showMinimized);
        connect(m_titleBar, &MainTitleBar::maximizeTriggered, this, [this](const bool max) {
            if (max)
                showMaximized();
            else
                showNormal();
        });
        connect(m_titleBar, &MainTitleBar::closeTriggered, this,
                &DetachedPanelWindow::reattachRequested);
    }
#ifdef Q_OS_MAC
    // setTitleBar() clears the native button area, so register it afterwards.
    m_agent->setSystemButtonArea(m_titleBar->trafficLightArea());
    WindowFrameUtils::mergeTitleBarIntoContent(this);
#endif
    for (auto *region : m_titleBar->widgetInteractiveHitRegions())
        m_agent->setHitTestVisible(region);
}

void DetachedPanelWindow::moveContentFrom(EditorWorkspaceHost &source) {
    source.moveEditorTo(*m_workspace);
    // The canvas selects the surface type before the window agent applies native flags.
    if (!m_useNativeFrame && !m_agent)
        setupWindowAgent();
}

void DetachedPanelWindow::moveContentTo(EditorWorkspaceHost &destination) {
    m_workspace->moveEditorTo(destination);
}

QWidget *DetachedPanelWindow::contentWidget() const {
    return m_workspace->editor();
}

MainTitleBar *DetachedPanelWindow::titleBar() const {
    return m_titleBar;
}

MainMenuView *DetachedPanelWindow::menuView() const {
    return m_menuView;
}

void DetachedPanelWindow::setTitleSuffix(const QString &suffix) {
    if (m_titleSuffix == suffix)
        return;
    m_titleSuffix = suffix;
    refreshWindowTitle();
}

void DetachedPanelWindow::refreshWindowTitle() {
    auto base = m_mainWindow ? m_mainWindow->windowTitle() : QString();
    if (base.isEmpty())
        base = QGuiApplication::applicationDisplayName();
    setWindowTitle(WindowFrameUtils::composeWindowTitle(base, m_titleSuffix));
}

void DetachedPanelWindow::dragEnterEvent(QDragEnterEvent *event) {
    const auto files = ExternalFileClassifier::classifyDrop(event->mimeData()->urls());
    if (m_mainWindow && files.projectsOnly())
        event->acceptProposedAction();
    else
        event->ignore();
}

void DetachedPanelWindow::dropEvent(QDropEvent *event) {
    const auto files = ExternalFileClassifier::classifyDrop(event->mimeData()->urls());
    if (m_mainWindow && files.projectsOnly()) {
        event->acceptProposedAction();
        m_mainWindow->newOrOpenProject(this, files.projects,
                                       AppOptionsGlobal::ProjectWindowMode::CurrentWindow);
    }
}

bool DetachedPanelWindow::event(QEvent *event) {
    // Keep the right-edge workaround filter attached to the platform window.
    // Re-installing is idempotent and covers a recreated native window.
    if (event->type() == QEvent::WinIdChange) {
        if (auto *window = windowHandle()) {
            ObjectContext::bind(window);
            window->installEventFilter(this);
        }
    } else if (event->type() == QEvent::Show && !m_useNativeFrame) {
        // As in MainWindow, AppKit may attach the NSWindow after Show. Repeat
        // the idempotent merge once it is on screen, including re-detach flows.
        QTimer::singleShot(0, this, [this] { WindowFrameUtils::mergeTitleBarIntoContent(this); });
    } else if (event->type() == QEvent::WindowActivate && !m_useNativeFrame) {
        WindowFrameUtils::mergeTitleBarIntoContent(this);
    }
    return Window::event(event);
}

bool DetachedPanelWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == windowHandle()) {
        switch (event->type()) {
            case QEvent::MouseMove:
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick: {
                const auto *mouseEvent = static_cast<QMouseEvent *>(event);
                const QPointF pos = mouseEvent->position();
                // Same right-edge gap workaround as MainWindow::eventFilter; see
                // docs/design/title-bar-edge-deadzone-fix-design.md. With an
                // independent window the maximized close button now reaches the
                // screen edge, so the panel needs the same compensation.
                if (pos.x() >= width() - 1.0 && m_titleBar->systemButtonAt(pos)) {
                    const QPointF fixedPos(width() - 1.5, pos.y());
                    QMouseEvent fixed(mouseEvent->type(), fixedPos, fixedPos,
                                      mouseEvent->globalPosition(), mouseEvent->button(),
                                      mouseEvent->buttons(), mouseEvent->modifiers(),
                                      mouseEvent->source(), mouseEvent->pointingDevice());
                    fixed.setTimestamp(mouseEvent->timestamp());
                    QCoreApplication::sendEvent(watched, &fixed);
                    return true;
                }
                break;
            }
            default:
                break;
        }
    }
    return Window::eventFilter(watched, event);
}

void DetachedPanelWindow::closeEvent(QCloseEvent *event) {
    // The panel content is a singleton owned by the main window. Closing this
    // window means docking it back, not destroying the editing state.
    event->ignore();
    emit reattachRequested();
}
