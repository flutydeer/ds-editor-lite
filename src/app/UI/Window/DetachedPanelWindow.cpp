#include "DetachedPanelWindow.h"

#include "MainWindow.h"
#include "Modules/Import/ExternalFileClassifier.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/TitleBarSections.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QMimeData>


namespace {
    // A detached panel is an editing surface, not a compact tool palette.
    constexpr int kMinimumWindowWidth = 960;
} // namespace

DetachedPanelWindow::DetachedPanelWindow(MainWindow *mainWindow, const bool useNativeFrame)
    : m_mainWindow(mainWindow) {
    setProperty("dsProjectWindow", QVariant::fromValue<QObject *>(mainWindow));
    controls()->setProperty("dsProjectWindow", QVariant::fromValue<QObject *>(mainWindow));
    m_menuView = new MainMenuView(mainWindow, controls());
    auto sections = TitleBarSections::forDetachedPanel(useNativeFrame);
    sections.mainMenu = !m_menuView->isNativeMenuBar();
    m_titleBar = new MainTitleBar(m_menuView, controls(), sections);
    setTitleBar(m_titleBar, useNativeFrame);
    setMinimumWidth(kMinimumWindowWidth);
    refreshWindowTitle();
    if (mainWindow)
        connect(mainWindow, &QWindow::windowTitleChanged, this, &DetachedPanelWindow::refreshWindowTitle);
    connect(m_titleBar, &MainTitleBar::minimizeTriggered, this, &QWindow::showMinimized);
    connect(m_titleBar, &MainTitleBar::maximizeTriggered, this, [this](bool maximize) {
        maximize ? showMaximized() : showNormal();
    });
    connect(m_titleBar, &MainTitleBar::closeTriggered, this, &DetachedPanelWindow::reattachRequested);
#ifdef Q_OS_WIN
    // The custom frame removes the native caption when the HWND is created.
    // Finish that change before WindowPlacement sets the client rectangle.
    if (!useNativeFrame)
        create();
#endif
}

void DetachedPanelWindow::moveContentFrom(EditorWorkspaceHost &source) {
    source.moveEditorTo(*this);
}

void DetachedPanelWindow::moveContentTo(EditorWorkspaceHost &destination) {
    moveEditorTo(destination);
}

QWidget *DetachedPanelWindow::contentWidget() const {
    return editor();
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
    auto base = m_mainWindow ? m_mainWindow->title() : QString();
    if (base.isEmpty())
        base = QGuiApplication::applicationDisplayName();
    setTitle(WindowFrameUtils::composeWindowTitle(base, m_titleSuffix));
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
        m_mainWindow->newOrOpenProject(controls(), files.projects,
                                       AppOptionsGlobal::ProjectWindowMode::CurrentWindow);
    }
}

void DetachedPanelWindow::closeEvent(QCloseEvent *event) {
    // The document keeps the live editor when its detached window closes.
    event->ignore();
    emit reattachRequested();
}
