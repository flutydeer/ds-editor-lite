#include "tst_native_desktop.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/PanelControls.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"

#include <lite/GUI/Controls/OverlaySplitter.h>
#include <lite/GUI/Controls/Button.h>
#include "UI/Views/MainTitleBar/SystemWindowButton.h"
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QtTest/QTest>
#include <QMouseEvent>
#include <QPointer>
#include <QQuickItem>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QSplitterHandle>
#include <QSignalSpy>
#include <QWindow>

#ifdef Q_OS_WIN
#  include <Windows.h>
#endif

namespace {
    class ResizeProbe final : public QWidget {
    public:
        int zeroHeightResizeCount = 0;

    protected:
        void resizeEvent(QResizeEvent *event) override {
            QWidget::resizeEvent(event);
            if (event->size().height() == 0)
                ++zeroHeightResizeCount;
        }
    };


}

void NativeDesktopTests::visibilityAndCollapsedPane() {
    QWidget host;
    host.resize(640, 480);
    auto *splitter = new OverlaySplitter(Qt::Vertical, &host);
    splitter->setGeometry(host.rect());
    splitter->addWidget(new QWidget);
    auto *pane = new ResizeProbe;
    splitter->addWidget(pane);
    host.show();
    QTRY_VERIFY(host.findChild<SplitterOverlayGrip *>());
    auto *grip = host.findChild<SplitterOverlayGrip *>();
    QTRY_VERIFY(grip->isVisible());
    splitter->setSizes({1, 0});
    QTRY_COMPARE(pane->height(), 0);
    QVERIFY(pane->zeroHeightResizeCount > 0);
    splitter->hide();
    QTRY_VERIFY(!grip->isVisible());
    splitter->show();
    QTRY_VERIFY(grip->isVisible());
}

void NativeDesktopTests::reparentAndDestructionKeepGripOwnership() {
    QWidget firstHost;
    firstHost.resize(640, 480);
    auto *splitter = new OverlaySplitter(Qt::Vertical, &firstHost);
    splitter->setGeometry(firstHost.rect());
    splitter->addWidget(new QWidget);
    splitter->addWidget(new QWidget);
    firstHost.show();
    QTRY_VERIFY(firstHost.findChild<SplitterOverlayGrip *>());
    QPointer<SplitterOverlayGrip> grip = firstHost.findChild<SplitterOverlayGrip *>();

    QWidget secondHost;
    secondHost.resize(640, 480);
    secondHost.show();
    splitter->setParent(&secondHost);
    splitter->setGeometry(secondHost.rect());
    splitter->show();
    QTRY_VERIFY(grip && grip->isVisible());
    QVERIFY(!firstHost.findChild<SplitterOverlayGrip *>());
    QCOMPARE(secondHost.findChild<SplitterOverlayGrip *>(), grip.data());
    delete splitter;
    QVERIFY(grip.isNull());
}

void NativeDesktopTests::customWindowButtonsKeepTheDetachedPanelAndDocument_data() {
    QTest::addColumn<bool>("nativeChildSurfaces");
    QTest::newRow("window-surface") << false;
#ifdef Q_OS_WIN
    QTest::newRow("native-child-surfaces") << true;
#endif
}

void NativeDesktopTests::customWindowButtonsKeepTheDetachedPanelAndDocument() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Custom window frames require a native window backend");
#ifdef Q_OS_WIN
    QFETCH(bool, nativeChildSurfaces);
    const auto siblings = Qt::AA_DontCreateNativeWidgetSiblings;
    const auto previous = QCoreApplication::testAttribute(siblings);
    const auto restoreSurfaces =
        qScopeGuard([=] { QCoreApplication::setAttribute(siblings, previous); });
    if (nativeChildSurfaces)
        QCoreApplication::setAttribute(siblings, false);
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Failed to create .*swapchain.*")));
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Texture .* belongs to QRhi .*")));
#endif
    const auto buttonPosition = [](QWindow &host, const QQuickItem &button) {
        const auto global = button.mapToGlobal(button.boundingRect().center());
        return host.mapFromGlobal(global).toPoint();
    };
    const auto clickButton = [buttonPosition](QWindow &host, const QQuickItem &button) {
        QTest::mouseClick(&host, Qt::LeftButton, {}, buttonPosition(host, button));
    };
#ifdef Q_OS_WIN
    const auto nativeHit = [buttonPosition](QWindow &host, const QQuickItem &button) {
        const auto client = buttonPosition(host, button) * host.devicePixelRatio();
        POINT position{client.x(), client.y()};
        const auto handle = reinterpret_cast<HWND>(host.winId());
        ClientToScreen(handle, &position);
        return SendMessageW(handle, WM_NCHITTEST, 0, MAKELPARAM(position.x, position.y));
    };
#endif
    const auto exerciseButtons = [&](QWindow &host, MainTitleBar &chrome) {
        using Role = SystemWindowButton::Role;
        if (TitleBarSections::currentPlatform() == ChromePlatform::MacOS) {
            auto *traffic = chrome.quickTrafficLightArea();
            QVERIFY(traffic && traffic->isVisible() && !traffic->size().isEmpty());
            QCOMPARE(traffic->window(), &host);
            QVERIFY(!chrome.quickSystemButton(Role::Minimize));
            QVERIFY(!chrome.quickSystemButton(Role::Maximize));
            QVERIFY(!chrome.quickSystemButton(Role::Close));
            QCOMPARE(chrome.quickTitleBarItem()->mapToScene(QPointF{}).y(), 0.0);
            return;
        }
        auto *minimize = chrome.quickSystemButton(Role::Minimize);
        auto *maximize = chrome.quickSystemButton(Role::Maximize);
        QVERIFY(minimize && maximize);
        host.showNormal();
        host.requestActivate();
        QTRY_VERIFY(!host.windowStates().testFlag(Qt::WindowMaximized) && host.isActive());
        QVERIFY(minimize->isVisible() && maximize->isVisible());
#ifdef Q_OS_WIN
        QCOMPARE(nativeHit(host, *minimize), LRESULT(HTMINBUTTON));
        QCOMPARE(nativeHit(host, *maximize), LRESULT(HTMAXBUTTON));
#endif
        clickButton(host, *maximize);
        QTRY_VERIFY2(host.windowStates().testFlag(Qt::WindowMaximized), host.metaObject()->className());
        clickButton(host, *maximize);
        QTRY_VERIFY(!host.windowStates().testFlag(Qt::WindowMaximized));
        clickButton(host, *minimize);
        QTRY_VERIFY(host.windowStates().testFlag(Qt::WindowMinimized));
        host.showNormal();
        host.requestActivate();
        QTRY_VERIFY(!host.windowStates().testFlag(Qt::WindowMinimized) && host.isActive());
    };
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    const auto nativeFrame = appOptions->appearance()->useNativeFrame;
    const auto detachEnabled = appOptions->developer()->enablePanelDetach;
    const auto detachedGeometrySetting = appOptions->window()->detachedPanelGeometry();
    const auto restoreOptions = qScopeGuard([&] {
        appOptions->appearance()->useNativeFrame = nativeFrame;
        appOptions->developer()->enablePanelDetach = detachEnabled;
        appOptions->window()->setDetachedPanelGeometry(detachedGeometrySetting);
    });
    appOptions->appearance()->useNativeFrame = false;
    appOptions->developer()->enablePanelDetach = true;
    appOptions->window()->setDetachedPanelGeometry({});
    MainWindow window;
    TestSupport::placeWindowOnScreen(window, {1200, 800});
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *mainTitle = window.controls()->findChild<MainTitleBar *>();
    QVERIFY(mainTitle);
    exerciseButtons(window, *mainTitle);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    auto *bottom = window.controls()->findChild<BottomPanelView *>();
    QVERIFY(bottom);
#ifdef Q_OS_WIN
    // A native integration can request a child HWND after the workspace is visible.
    if (nativeChildSurfaces)
        QVERIFY(bottom->winId());
#endif
    auto *workspace = &window;
    QVERIFY(workspace);
    QCoreApplication::processEvents();
    const auto reattach = qScopeGuard([&] {
        if (auto *detached = window.detachedPanelWindow();
            detached && detached->isVisible())
            detached->close();
    });
    const auto before = fixture.context->m_coreRuntime->documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    auto *trackPanel = window.controls()->findChild<TrackEditorView *>();
    QVERIFY(trackPanel && trackPanel->panelVisible());
    const auto sizes = workspace->panelSizes();
    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    // The panel must be nobody's owned window, otherwise Windows drops the
    // taskbar entry and keeps it unconditionally above the main window.
    QCOMPARE(detached->parent(), nullptr);
    QVERIFY(detached);
    QCOMPARE(detached->transientParent(), nullptr);
#ifdef Q_OS_WIN
    const auto detachedHandle = reinterpret_cast<HWND>(detached->winId());
    QVERIFY(detachedHandle);
    QVERIFY(GetWindow(detachedHandle, GW_OWNER) == nullptr);
    QVERIFY((GetWindowLongPtrW(detachedHandle, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0);
    QVERIFY(QTest::qWaitForWindowExposed(detached));
    const auto initialClientHeight =
        qMin(qMax(sizes.last(), 480), detached->screen()->availableGeometry().height());
    QCOMPARE(detached->height(), initialClientHeight);
#endif
    TestSupport::placeWindowOnScreen(*detached, {960, 400});
    detached->requestActivate();
    QTRY_VERIFY(detached->isActive());
    auto *chrome = detached->titleBar();
    exerciseButtons(*detached, *chrome);
    if (QTest::currentTestFailed())
        return;
    const auto closeDetached = [&](DetachedPanelWindow &host) {
        if (TitleBarSections::currentPlatform() == ChromePlatform::MacOS) {
            // AppKit buttons are not QWidgets. Exercise the close-event path
            // they use rather than looking for a custom Qt close button.
            host.close();
        } else {
            auto *close = host.titleBar()->quickSystemButton(SystemWindowButton::Role::Close);
            QVERIFY(close);
#ifdef Q_OS_WIN
            QCOMPARE(nativeHit(host, *close), LRESULT(HTCLOSE));
#endif
            clickButton(host, *close);
        }
    };
    QVERIFY(window.setEditorPanelVisibility(true, false));
    QTRY_VERIFY(!bottom->panelVisible());
    QVERIFY(appStatus->bottomPanelCollapsed);
    QVERIFY(!appStatus->trackPanelCollapsed);
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    QTRY_VERIFY(bottom->panelVisible());
    QVERIFY(!appStatus->bottomPanelCollapsed);
    QVERIFY(window.setEditorPanelVisibility(false, true));
    QVERIFY(appStatus->trackPanelCollapsed);
    QTRY_VERIFY(!trackPanel->panelVisible());
    QVERIFY(bottom->panelVisible());
    QVERIFY(window.setEditorPanelVisibility(true, true));
    QTRY_VERIFY(trackPanel->panelVisible());
    QVERIFY(!appStatus->trackPanelCollapsed && !appStatus->bottomPanelCollapsed);
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    const auto detachedGeometry = detached->geometry();
    auto *panelHeader = bottom->titleBar()->quickContent();
    QCOMPARE(panelHeader->window(), static_cast<QQuickWindow *>(detached));
    bool awaitingSwap = false;
    bool presented = false;
    QObject presentationObserver;
    // Scene synchronization blocks the GUI thread, so it can identify the frame
    // that contains the docked panel. The swap result is delivered to the test thread.
    connect(&window, &QQuickWindow::afterSynchronizing, &presentationObserver,
            [&] {
                if (!awaitingSwap && panelHeader->window() == &window && panelHeader->isVisible()) {
                    awaitingSwap = true;
                    connect(&window, &QQuickWindow::frameSwapped, &presentationObserver,
                            [&] { presented = true; },
                            Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
                }
            },
            Qt::DirectConnection);
    closeDetached(*detached);
    QTRY_VERIFY(!detached->isVisible() && bottom->panelVisible());
    QCOMPARE(detached->contentWidget(), nullptr);
    QCOMPARE(workspace->editor(), bottom);
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    QTRY_VERIFY2(presented, "The main window did not present the docked panel");
    // Docking restores the panel's own dock controls.
    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    QTRY_COMPARE(detached->geometry(), detachedGeometry);
    closeDetached(*detached);
    QTRY_VERIFY(!detached->isVisible() && bottom->panelVisible());
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::mainWindowSplitterDragRestoresPanelSizes() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Splitter dragging requires a native window backend");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.initialize(), qPrintable(fixture.error));
    MainWindow window;
    TestSupport::placeWindowOnScreen(window, {1200, 800});
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    auto *bottom = window.controls()->findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *workspace = &window;
    auto *tracks = window.controls()->findChild<TrackEditorView *>();
    QVERIFY(workspace && tracks);
    // Leave a small amount of movable space above the panes' minimum heights.
    window.resize(window.width(), window.minimumSizeHint().height() + 32);
    QCoreApplication::processEvents();
    QVERIFY(workspace->rootObject());
    auto *handle = workspace->rootObject()->property("divider").value<QQuickItem *>();
    QVERIFY(handle && handle->isVisible());
    QSignalSpy moved(workspace, &EditorWorkspaceHost::panelsDragged);
    const auto dragTo = [&](int y) {
        const auto offset = handle->boundingRect().center();
        const auto press = handle->mapToScene(offset).toPoint();
        const auto titleHeight = workspace->rootObject()->property("titleHeight").toInt();
        const QPoint sceneTarget(qRound(offset.x()) + qRound(handle->x()),
                                 titleHeight + y + qRound(offset.y()));
        const auto target = sceneTarget;
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(&window, target);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, target);
    };
    const auto document = fixture.context->m_coreRuntime->documentVersion();
    const auto initial = workspace->panelSizes();
    const auto shrinkable = [&](int index) {
        QWidget *pane = index == 0 ? static_cast<QWidget *>(tracks) : bottom;
        const auto minimum = pane->minimumSizeHint().expandedTo(pane->minimumSize()).height();
        return initial.at(index) - minimum;
    };
    const auto topRoom = shrinkable(0);
    const auto bottomRoom = shrinkable(1);
    QVERIFY2(qMax(topRoom, bottomRoom) > 0, "The window must leave room for a splitter drag");
    const auto distance = qBound(1, qMax(topRoom, bottomRoom) / 2, 40);
    dragTo(initial.first() + (topRoom > bottomRoom ? -distance : distance));
    QTRY_VERIFY(!moved.isEmpty());
    QTRY_VERIFY(workspace->panelSizes() != initial);
    const auto resized = workspace->panelSizes();
    QVERIFY(resized.first() > 0 && resized.last() > 0);

    dragTo(0);
    QTRY_COMPARE(workspace->panelSizes().first(), 0);
    auto state = window.captureEditorViewState();
    QVERIFY(!state.layout.trackPanelVisible);
    QVERIFY(state.layout.bottomPanelVisible);
    QVERIFY(window.setEditorPanelVisibility(true, true));
    QTRY_COMPARE(workspace->panelSizes(), resized);

    dragTo(workspace->rootObject()->property("available").toInt());
    QTRY_COMPARE(workspace->panelSizes().last(), 0);
    state = window.captureEditorViewState();
    QVERIFY(state.layout.trackPanelVisible);
    QVERIFY(!state.layout.bottomPanelVisible);
    QVERIFY(window.setEditorPanelVisibility(true, true));
    QTRY_COMPARE(workspace->panelSizes(), resized);
    state = window.captureEditorViewState();
    QVERIFY(state.layout.trackPanelVisible && state.layout.bottomPanelVisible);
    QCOMPARE(state.layout.bottomPanelPageId, QStringLiteral("MixConsole"));
    QCOMPARE(fixture.context->m_coreRuntime->documentVersion(), document);
    QVERIFY(!historyManager->canUndo());
}

void NativeDesktopTests::dragGrip_data() {
    QTest::addColumn<int>("orientation");
    QTest::newRow("horizontal") << int(Qt::Horizontal);
    QTest::newRow("vertical") << int(Qt::Vertical);
}

void NativeDesktopTests::dragGrip() {
    QFETCH(int, orientation);
    QWidget host;
    host.resize(640, 480);
    auto *splitter = new OverlaySplitter(Qt::Orientation(orientation), &host);
    splitter->setGeometry(host.rect());
    splitter->addWidget(new QWidget);
    splitter->addWidget(new QWidget);
    host.show();
    QTRY_VERIFY(host.findChild<SplitterOverlayGrip *>());
    auto *grip = host.findChild<SplitterOverlayGrip *>();
    QTRY_VERIFY(grip->isVisible());
    const auto before = splitter->sizes();
    QCOMPARE(before.size(), 2);
    const auto press = grip->rect().center();
    const auto global = grip->mapToGlobal(press);
    const auto movement = orientation == Qt::Horizontal ? QPoint(40, 0) : QPoint(0, 40);
    QTest::mousePress(grip, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(press + movement), QPointF(global + movement),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &move);
    QTest::mouseRelease(grip, Qt::LeftButton);
    QTRY_VERIFY(splitter->sizes().first() > before.first());
    QVERIFY(splitter->sizes().last() < before.last());
    const auto released = splitter->sizes();
    QApplication::sendEvent(grip, &move);
    QCOMPARE(splitter->sizes(), released);
}
