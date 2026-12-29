#include "QuickDialogWindow.h"
#include <lite/GUI/Controls/Toast.h>
#include <QTimer>
#include "DialogCommand.h"
#include "UI/Quick/DialogFocus.h"

#include "Model/AppOptions/AppOptions.h"
#include "UI/Quick/ControlStyle.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QCloseEvent>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickItem>
#include <QWKQuick/quickwindowagent.h>
#include <qqml.h>

static void registerDialogCommands() {
    qmlRegisterUncreatableMetaObject(DialogCommand::staticMetaObject, "DsEditor.Controls", 1, 0,
                                     "DialogCommand", "Dialog commands are provided by the form");
}
Q_COREAPP_STARTUP_FUNCTION(registerDialogCommands)

QuickDialogWindow::QuickDialogWindow(WindowDialogs::Owner owner) {
    initialize(owner, Frame::Application);
}

QuickDialogWindow::QuickDialogWindow(QQmlEngine &engine, WindowDialogs::Owner owner, Frame frame)
    : QQuickView(&engine, nullptr) {
    initialize(owner, frame);
}

QuickDialogWindow::~QuickDialogWindow() = default;

void QuickDialogWindow::initialize(WindowDialogs::Owner owner, Frame frame) {
    if (!owner)
        owner = WindowDialogs::defaultOwner();
    const auto context = ObjectContext::of(owner);
    const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
    ObjectContext::bind(this);
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    if (owner) {
        setScreen(owner->screen());
        setTransientParent(owner);
        setIcon(owner->icon());
        connect(owner, &QObject::destroyed, this, &QuickDialogWindow::dismissWindow);
    }
    m_nativeFrame = frame == Frame::Native || appOptions->appearance()->effectiveUseNativeFrame();
    Qt::WindowFlags flags = Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                            Qt::WindowCloseButtonHint;
#ifdef Q_OS_MAC
    if (!m_nativeFrame)
        flags |= Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
#endif
    setFlags(flags);
    registerScreenControls();
    installEditorQuickIcons(*engine());
    setResizeMode(SizeRootObjectToView);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &QuickDialogWindow::updateAppearance);
    initializeAnimation();
}

void QuickDialogWindow::initializeScene() {
    // Window.window exposes this object to QML. Load the shell after the derived
    // dialog's meta-object is available, including its form properties and slots.
    m_frameActive = QGuiApplication::focusWindow() == this;
    setInitialProperties({{QStringLiteral("nativeFrame"), m_nativeFrame},
                          {QStringLiteral("showCloseButton"), flags().testFlag(Qt::WindowCloseButtonHint)},
                          {"frame", QVariant::fromValue(this)}});
    setSource(QUrl(QStringLiteral("qrc:/ui/DialogWindow.qml")));
    if (!rootObject() || !m_bodyPane || !m_titleBar) {
        qWarning() << "Could not load the dialog window" << errors();
        m_failedSource = source();
        m_bodyPane = nullptr;
        m_titleBar = nullptr;
        m_systemArea = nullptr;
        return;
    }
    if (!m_nativeFrame && QGuiApplication::platformName() != QStringLiteral("windows"))
        installCustomFrame();
    updateAppearance();
}

qreal QuickDialogWindow::titleBarHeight() const {
    return m_titleBar ? m_titleBar->height() : 0;
}

int QuickDialogWindow::focusedCommand(int fallback) const {
    const auto *focus = DialogFocus::of(activeFocusItem());
    return focus ? focus->command.value_or(fallback) : fallback;
}

void QuickDialogWindow::attachFrame(QQuickItem *pane, QQuickItem *titleBar, QQuickItem *systemArea) {
    m_bodyPane = pane;
    m_titleBar = titleBar;
    m_systemArea = systemArea;
}

void QuickDialogWindow::installCustomFrame() {
    auto *agent = new QWK::QuickWindowAgent(this);
    agent->setup(this);
    agent->setTitleBar(m_titleBar);
#ifdef Q_OS_MAC
    agent->setParent(rootObject());
    agent->setSystemButtonArea(m_systemArea);
    WindowFrameUtils::mergeTitleBarIntoContent(*this);
#else
    agent->setSystemButton(QWK::WindowAgentBase::Close, m_systemArea);
#endif
}

void QuickDialogWindow::updateAppearance() {
    setColor(ThemeManager::instance()->semanticColor(ThemeToken::SurfaceWindow));
    if (handle())
        WindowFrameUtils::applyFrameEffects(*this);
}

QQuickItem *QuickDialogWindow::setBodySource(const QUrl &source, const QVariantMap &properties) {
    delete m_body;
    m_body = nullptr;
    if (source.isEmpty())
        return nullptr;
    if (!rootObject() || !m_bodyPane)
        initializeScene();
    m_body = loadDialogItem(m_bodyPane, source, properties);
    return m_body;
}

QQuickItem *QuickDialogWindow::loadDialogItem(QQuickItem *pane, const QUrl &source,
                                              const QVariantMap &properties) {
    if (pane) {
        if (auto *item = createEditorSceneItem(*engine(), *pane, source, properties)) {
            m_failedSource.clear();
            return item;
        }
    }
    if (pane || m_failedSource.isEmpty())
        m_failedSource = source;
    // Constructors may still measure the content before the failed dialog can be dismissed.
    auto *placeholder = new QQuickItem(contentItem());
    placeholder->setEnabled(false);
    return placeholder;
}

bool QuickDialogWindow::runModal() {
    if (m_modalLoop)
        return false;
    QEventLoop loop;
    m_modalLoop = &loop;
    const auto originalModality = modality();
    if (originalModality == Qt::NonModal)
        setModality(Qt::ApplicationModal);
    const WindowDialogs::DialogExecution execution(this);
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    QPointer<QuickDialogWindow> guard(this);
    show();
    if (guard && isVisible())
        loop.exec(QEventLoop::DialogExec);
    if (!guard)
        return false;
    m_modalLoop = nullptr;
    if (originalModality == Qt::NonModal)
        setModality(originalModality);
    return !guard.isNull();
}

void QuickDialogWindow::dismissWindow() {
    if (!isVisible())
        return;
    QPointer<QuickDialogWindow> guard(this);
    QPointer<QWindow> owner = transientParent();
    const auto *focused = QGuiApplication::focusWindow();
    const bool returnFocus = owner && isModal() &&
        (focused == this || (focused && isAncestorOf(focused, QWindow::IncludeTransients)));
    // Hiding ends the native modal session and preserves the platform window for reopening.
    hide();
    focused = QGuiApplication::focusWindow();
    if (returnFocus && owner && owner->isVisible() && !WindowDialogs::blockingWindow(*owner) &&
        (!focused || focused == this || !focused->isVisible() ||
         focused->isAncestorOf(owner, QWindow::IncludeTransients)))
        owner->requestActivate();
    if (guard)
        emit closed();
}

void QuickDialogWindow::showSceneError() const {
    Toast::show(tr("Could not open %1. Check the installation and try again.")
                    .arg(m_failedSource.fileName()));
}

void QuickDialogWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    if (!sceneReady()) {
        QTimer::singleShot(0, this, [this] {
            if (!isVisible() || sceneReady())
                return;
            // A missing progress form is not a request to cancel its task.
            showSceneError();
            dismissWindow();
        });
        return;
    }
    ensureModalScope();
    if (!m_placed) {
        m_placed = true;
        if (!m_nativeFrame && rootObject() &&
            QGuiApplication::platformName() == QStringLiteral("windows")) {
            // Keep the client size Windows allocated when replacing the native caption
            // before the first presentation.
            const auto allocatedClient = size();
            installCustomFrame();
            if (windowState() == Qt::WindowNoState)
                resize(allocatedClient);
        }
        placeInitialWindow();
    }
    WindowFrameUtils::applyFrameEffects(*this);
    if (!m_nativeFrame)
        WindowFrameUtils::mergeTitleBarIntoContent(*this);
}

void QuickDialogWindow::placeInitialWindow() {
    WindowDialogs::centerOnOwner(*this);
}

void QuickDialogWindow::setShowWithoutActivating() {
    WindowFrameUtils::setShowWithoutActivating(*this);
}

void QuickDialogWindow::setProjectModal(ProjectModality mode) {
    if (m_projectModality != mode)
        m_modalScope.reset();
    m_projectModality = mode;
    setModality(mode == ProjectModality::NonModal ? Qt::NonModal : Qt::WindowModal);
    if (isVisible())
        ensureModalScope();
}

void QuickDialogWindow::ensureModalScope() {
    if (m_projectModality == ProjectModality::NonModal || m_modalScope)
        return;
    m_modalScope = std::make_unique<WindowDialogs::ProjectModalScope>(
        *this, m_projectModality == ProjectModality::Exclusive ? this : nullptr);
}

void QuickDialogWindow::hideEvent(QHideEvent *event) {
    // QWindow delivers Hide after updating the native modal session.
    if (m_modalLoop)
        m_modalLoop->quit();
    m_modalScope.reset();
    QQuickView::hideEvent(event);
}

void QuickDialogWindow::closeEvent(QCloseEvent *event) {
    QQuickView::closeEvent(event);
    if (event->isAccepted())
        dismissWindow();
}

bool QuickDialogWindow::event(QEvent *event) {
    if (!sceneReady() && event->type() == QEvent::KeyPress) {
        event->accept();
        return true;
    }
    const auto context = ObjectContext::of(this);
    const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
    const QPointer<QuickDialogWindow> guard(this);
    const auto result = QQuickView::event(event);
    if (!guard)
        return result;
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate) {
        const bool active = event->type() == QEvent::WindowActivate;
        if (m_frameActive != active) {
            m_frameActive = active;
            emit frameActiveChanged();
        }
        if (active && !m_nativeFrame)
            WindowFrameUtils::mergeTitleBarIntoContent(*this);
    }
    if (event->type() == QEvent::ApplicationFontChange ||
        event->type() == QEvent::DevicePixelRatioChange || event->type() == QEvent::LanguageChange)
        updateAppearance();
    return result;
}
