#include "tst_native_desktop.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include <lite/GUI/Controls/Menu.h>
#include <QSignalSpy>

void NativeDesktopTests::documentMenusReturnInputToTheVisibleEditor() {
    if (!qEnvironmentVariableIsSet("DSEL_TEST_GUI_LIFECYCLE")) {
        runIsolatedDesktopCase(std::chrono::seconds(45));
        return;
    }
    GuiAppFixture application;
    QVERIFY(application.initialize());
    TestSupport::MainWindowFixture fixture(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                           false);
    fixture.show();
    auto &main = *fixture.window;
    auto *panel = main.controls()->findChild<BottomPanelView *>();
    QVERIFY(panel);
    auto *tabs = panel->titleBar()->tabBar();
    const auto interaction = beginIsolatedDesktopInteraction();
    const auto exercise = [&](EditorWorkspaceHost &window, MainTitleBar &title) {
        auto *bar = title.menuView();
        bar->setNativeMenuBar(false);
        title.setInWindowMenu(true);
        window.raise();
        window.requestActivate();
        QVERIFY(QTest::qWaitForWindowFocused(&window));
        auto *stripWidget = bar->quickStripWidget();
        QVERIFY(stripWidget && stripWidget->rootObject());
        QTRY_COMPARE(stripWidget->rootObject()->window(), &window);
        const auto commands = bar->topLevelMenuActions();
        QVERIFY(!commands.isEmpty());
        for (auto *entry : commands) {
            auto *menu = entry->menu();
            QVERIFY(menu);
            if (bar->overflowedMenuActions().contains(entry)) {
                TestSupport::openMainMenu(*bar, *bar->overflowMenu());
                TestSupport::clickMenuRow(*bar, *bar->overflowMenu(), *entry);
            } else {
                TestSupport::openMainMenu(*bar, *menu);
            }
            if (QTest::currentTestFailed())
                return;
            QQuickItem *popup = nullptr;
            QTRY_VERIFY((popup = bar->menuSurface(menu)) && popup->window() &&
                        popup->window()->isExposed());
            QVERIFY(window.isAncestorOf(popup->window(), QWindow::IncludeTransients));
            QVERIFY(!popup->window()->grabWindow().isNull());
            QTest::keyClick(popup->window(), Qt::Key_Escape);
            QTRY_VERIFY(!bar->menuSurface(menu));
            if (auto *overflow = bar->menuSurface(bar->overflowMenu())) {
                QTest::keyClick(overflow->window(), Qt::Key_Escape);
                QTRY_VERIFY(!bar->menuSurface(bar->overflowMenu()));
            }
            QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
        }
        auto *selector = tabs->quickContent();
        QCOMPARE(selector->window(), &window);
        const int original = tabs->currentIndex();
        const int other = original == 0 ? 1 : 0;
        for (const int page : {other, original}) {
            const auto position = selector->mapToScene(tabs->tabRect(page).center()).toPoint();
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, position);
            QTRY_COMPARE(tabs->currentIndex(), page);
        }
        QSignalSpy frames(&window, &QQuickWindow::frameSwapped);
        window.update();
        QTRY_VERIFY(!frames.isEmpty());
    };
    auto *mainTitle = main.controls()->findChild<MainTitleBar *>();
    QVERIFY(mainTitle);
    exercise(main, *mainTitle);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(&main, "detachBottomPanel"));
    auto *detached = main.detachedPanelWindow();
    QVERIFY(detached && QTest::qWaitForWindowExposed(detached));
    exercise(*detached, *detached->titleBar());
    if (QTest::currentTestFailed())
        return;
    detached->close();
    QTRY_COMPARE(tabs->quickContent()->window(), &main);
}
