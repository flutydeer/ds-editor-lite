#include "tst_application_gui.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"

#include <lite/GUI/Controls/Menu.h>

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QKeySequence>
#include <QMenu>
#include <QPixmap>
#include <QProxyStyle>
#include <QScopeGuard>
#include <QSizePolicy>
#include <QStyle>

namespace {

    void settleMenuBar() {
        for (int i = 0; i < 3; ++i) {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            QCoreApplication::processEvents();
        }
    }

    QStringList titles(const QList<QAction *> &actions) {
        QStringList result;
        for (auto *action : actions)
            result.append(QString(action->text()).remove(QLatin1Char('&')));
        return result;
    }

    void saveMenuBarEvidence(MainMenuView &menuBar, const QString &stage) {
        const auto directory = qEnvironmentVariable("LITE_MENU_SCREENSHOT_DIR");
        if (directory.isEmpty())
            return;
        const QDir output(directory);
        auto *strip = menuBar.quickStripWidget()->rootObject();
        if (strip && strip->window() && output.mkpath(QStringLiteral("."))) {
            const auto frame = TestSupport::grabQuickItem(*strip->window(), *strip);
            QVERIFY(frame.save(output.filePath(QStringLiteral("main-menu-%1.png").arg(stage))));
        }
    }

    QList<QQuickItem *> presentedMenuButtons(MainMenuView &menuBar) {
        auto *widget = menuBar.quickStripWidget();
        auto *strip = widget ? widget->rootObject() : nullptr;
        if (!strip || !strip->isVisible() || !strip->window())
            return {};
        QList<QQuickItem *> buttons;
        for (auto *item : strip->childItems()) {
            if (item->isVisible() && item->property("modelData").isValid())
                buttons.append(item);
        }
        return buttons;
    }

    struct MenuBarProbe {
        TestSupport::MainWindowFixture fixture;
        MainMenuView *menuBar = nullptr;
        QAction *overflowAction = nullptr;

        MenuBarProbe() {
            fixture.show();
            menuBar = fixture.window->controls()->findChild<MainMenuView *>();
            overflowAction = menuBar ? menuBar->overflowAction() : nullptr;
        }

        void setWidth(int width) {
            TestSupport::resizeInlineMenu(*menuBar, width);
            settleMenuBar();
        }
    };

} // namespace

void ApplicationGuiTests::mainMenuMnemonicsAndArrowsNavigateApplicationCommands() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    auto &bar = *probe.menuBar;
    const auto commands = bar.topLevelMenuActions();
    QVERIFY(commands.size() >= 2);
    probe.setWidth(bar.sizeHint().width());
    auto *file = commands.front()->menu();
    auto *edit = commands.at(1)->menu();
    QVERIFY(file && edit);
    auto *owner = probe.fixture.window.get();
    const auto mnemonic = QKeySequence::mnemonic(file->title());
    QQuickItem *surface = nullptr;
    const auto fileIsExposed = [&] {
        surface = bar.menuSurface(file);
        return surface && surface->window() && surface->window()->isExposed();
    };
    if (!mnemonic.isEmpty()) {
        QTest::keySequence(owner, mnemonic);
        QTRY_VERIFY(fileIsExposed());
        QTRY_COMPARE(surface->property("currentIndex").toInt(), 0);
        QTest::keyClick(surface->window(), Qt::Key_Escape);
        QTRY_VERIFY(!bar.menuSurface(file));
    }

    // Pointer opening also covers keyboard navigation on platforms without Alt mnemonics.
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(fileIsExposed());
    const int selected = surface->property("currentIndex").toInt();
    if (selected < 0)
        QTest::keyClick(surface->window(), Qt::Key_Down);
    for (int i = 0; i < selected; ++i)
        QTest::keyClick(surface->window(), Qt::Key_Up);
    QTRY_COMPARE(surface->property("currentIndex").toInt(), 0);
    QTest::keyClick(surface->window(), Qt::Key_Right);
    QTRY_VERIFY(bar.menuSurface(edit));
    QVERIFY(!bar.menuSurface(file));
    QTest::keyClick(bar.menuSurface(edit)->window(), Qt::Key_Left);
    QTRY_VERIFY(bar.menuSurface(file));
    QTest::keyClick(bar.menuSurface(file)->window(), Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(file));
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    auto *grabber = bar.menuSurface(file)->window();
    auto *strip = bar.quickStripWidget()->rootObject();
    QVERIFY(strip && strip->window() == owner);
    const auto next = strip->mapToGlobal(bar.actionGeometry(edit->menuAction()).center());
    QTest::mouseMove(grabber, grabber->mapFromGlobal(next).toPoint());
    QTRY_VERIFY(bar.menuSurface(edit));
    QTest::keyClick(bar.menuSurface(edit)->window(), Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(edit));
}

void ApplicationGuiTests::mainMenuOverflowsFromRightToLeft() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);
    QVERIFY(probe.menuBar->overflowMenu());

    // The title bar must be allowed to shrink the menu bar. A fixed policy
    // would keep the full sizeHint and the overflow mechanism would never run.
    QVERIFY(probe.menuBar->sizePolicy().horizontalPolicy() != QSizePolicy::Fixed);
    const auto restoreWidth = qScopeGuard([&probe] {
        probe.menuBar->setMinimumWidth(0);
        probe.menuBar->setMaximumWidth(QWIDGETSIZE_MAX);
        settleMenuBar();
    });

    const auto menus = probe.menuBar->topLevelMenuActions();
    const auto allTitles = titles(menus);
    QVERIFY(allTitles.size() > 1);
    QVERIFY(!probe.overflowAction->icon().isNull());
    QVERIFY(!probe.overflowAction->toolTip().isEmpty());
    // Keep the mnemonic marker even where Qt's platform policy disables Alt
    // mnemonics. A normal QAction follows that policy without interception.
    QVERIFY(probe.overflowAction->text().contains(QLatin1Char('&')));
#ifdef Q_OS_MACOS
    QVERIFY(QKeySequence::mnemonic(probe.overflowAction->text()).isEmpty());
#else
    QVERIFY(!QKeySequence::mnemonic(probe.overflowAction->text()).isEmpty());
#endif

    const int fullWidth = probe.menuBar->sizeHint().width();
    // The title bar reserves enough space for the More Menus button.
    const int minWidth = probe.menuBar->minimumSizeHint().width();
    QVERIFY(fullWidth > minWidth);
    QVERIFY(minWidth > 40);
    probe.setWidth(fullWidth);
    QVERIFY(!probe.menuBar->isOverflowing());
    QVERIFY(probe.menuBar->overflowedMenuActions().isEmpty());
    QCOMPARE(probe.menuBar->actions(), menus);
    QCOMPARE(presentedMenuButtons(*probe.menuBar).size(), menus.size());
    saveMenuBarEvidence(*probe.menuBar, QStringLiteral("full"));

    QStringList firstOverflow;
    bool sawOverflow = false;
    for (int width = fullWidth - 4; width >= minWidth; width -= 4) {
        probe.setWidth(width);
        QCOMPARE(probe.menuBar->width(), width);

        const auto overflowed = probe.menuBar->overflowedMenuActions();
        // Every collapsed entry is the original menu action, not a proxy: it
        // still carries its QMenu, so the ellipsis popup shows real submenus.
        for (auto *action : overflowed)
            QVERIFY(action->menu() != nullptr);

        const auto current = titles(overflowed);
        // Collapse from the right. The popup keeps the original left-to-right
        // order, so each state is a suffix of the full list.
        QCOMPARE(current, allTitles.mid(allTitles.size() - current.size()));

        if (!current.isEmpty()) {
            QVERIFY(probe.menuBar->isOverflowing());
            QVERIFY(probe.menuBar->actions().contains(probe.overflowAction));
            const auto buttons = presentedMenuButtons(*probe.menuBar);
            QCOMPARE(buttons.size(), menus.size() - current.size() + 1);
            const auto *more = buttons.last();
            QVERIFY(more->property("modelData").toMap().value("overflow").toBool());
            QVERIFY(more->x() + more->width() <= width);

            // The button is laid out as an ordinary action, so the gap before
            // it equals the gap between any two normal menu items. Leftover
            // space from collapsing a menu stays on the right instead.
            if (buttons.size() > 1) {
                const auto *previous = buttons.at(buttons.size() - 2);
                const auto gap = more->x() - (previous->x() + previous->width());
                QVERIFY(gap >= 0);
                if (buttons.size() > 2) {
                    const auto *first = buttons.first();
                    QCOMPARE(gap, buttons.at(1)->x() - (first->x() + first->width()));
                } else {
                    QVERIFY(gap <= 8);
                }
            }
        }

        if (!current.isEmpty() && !sawOverflow) {
            sawOverflow = true;
            firstOverflow = current;
            saveMenuBarEvidence(*probe.menuBar, QStringLiteral("overflow"));
        }
        if (sawOverflow)
            QVERIFY(current.size() >= firstOverflow.size());
    }

    QVERIFY(sawOverflow);
    QCOMPARE(firstOverflow.last(), allTitles.last());
    QVERIFY(probe.menuBar->isOverflowing());
    QVERIFY(!probe.menuBar->overflowedMenuActions().isEmpty());
}

void ApplicationGuiTests::mainMenuOverflowRestoresWithoutHysteresis() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);
    const auto restoreWidth = qScopeGuard([&probe] {
        probe.menuBar->setMinimumWidth(0);
        probe.menuBar->setMaximumWidth(QWIDGETSIZE_MAX);
        settleMenuBar();
    });

    const int fullWidth = probe.menuBar->sizeHint().width();
    const int minWidth = probe.menuBar->minimumSizeHint().width();
    probe.setWidth(fullWidth);
    const auto wideHint = probe.menuBar->sizeHint().width();
    const auto wideMinimum = probe.menuBar->minimumSizeHint().width();

    int threshold = -1;
    for (int width = fullWidth - 4; width >= minWidth; width -= 4) {
        probe.setWidth(width);
        if (probe.menuBar->isOverflowing()) {
            threshold = width;
            break;
        }
    }
    QVERIFY(threshold > 0);
    const auto narrowTitles = titles(probe.menuBar->overflowedMenuActions());
    // Both hints come from the full menu set, never from the current split.
    // A hint that shrinks with the split would make the title bar oscillate.
    QCOMPARE(probe.menuBar->sizeHint().width(), wideHint);
    QCOMPARE(probe.menuBar->minimumSizeHint().width(), wideMinimum);

    probe.setWidth(fullWidth);
    settleMenuBar();
    QVERIFY(!probe.menuBar->isOverflowing());
    QVERIFY(probe.menuBar->overflowedMenuActions().isEmpty());

    probe.setWidth(threshold);
    settleMenuBar();
    QCOMPARE(titles(probe.menuBar->overflowedMenuActions()), narrowTitles);
    QVERIFY(probe.menuBar->isOverflowing());
}

void ApplicationGuiTests::mainMenuOverflowRecalculatesAfterTitleChange() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);

    auto &window = *probe.fixture.window;
    const auto wide = window.size();
    auto *strip = probe.menuBar->quickStripWidget()->rootObject();
    QVERIFY(strip && strip->window() == &window && strip->parentItem());
    auto *title = strip->parentItem()->parentItem();
    QVERIFY(title);
    QTRY_COMPARE(title->width(), qreal(wide.width()));
    QVERIFY(!probe.menuBar->isOverflowing());
    const qreal inlineWidth = strip->width();

    auto *last = probe.menuBar->topLevelMenuActions().last();
    const auto originalTitle = last->text();
    const auto restore = qScopeGuard([last, originalTitle] { last->setText(originalTitle); });
    last->setText(originalTitle + QStringLiteral(" Application Preferences").repeated(12));
    QVERIFY(probe.menuBar->sizeHint().width() > wide.width());
    const auto narrowWidth = window.minimumWidth();
    QVERIFY(narrowWidth > 0 && narrowWidth < wide.width());
    window.resize(narrowWidth, wide.height());

    QTRY_COMPARE(title->width(), qreal(narrowWidth));
    QTRY_VERIFY(probe.menuBar->isOverflowing());
    QVERIFY(probe.menuBar->overflowedMenuActions().contains(last));
    QVERIFY(!probe.overflowAction->text().isEmpty());
    const auto buttons = presentedMenuButtons(*probe.menuBar);
    QVERIFY(!buttons.isEmpty());
    const auto *more = buttons.last();
    QVERIFY(more->property("modelData").toMap().value("overflow").toBool());
    QVERIFY(more->isVisible() && more->isEnabled());
    QVERIFY(more->x() + more->width() <= strip->width());

    window.resize(wide);
    QTRY_COMPARE(title->width(), qreal(wide.width()));
    settleMenuBar();
    QVERIFY(probe.menuBar->overflowedMenuActions().contains(last));
    last->setText(originalTitle);
    QTRY_VERIFY(!probe.menuBar->isOverflowing());
    QTRY_COMPARE(strip->width(), inlineWidth);
    QCOMPARE(presentedMenuButtons(*probe.menuBar).size(),
             probe.menuBar->topLevelMenuActions().size());
}

void ApplicationGuiTests::mainMenuFitsAtSizeHintWithNativeMetrics() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);

    // Fusion reports 6px of PM_MenuBarItemSpacing, which absorbs a budget
    // error in sizeHint(). The Windows native style reports 0 spacing and a
    // 0 horizontal margin, so the full sizeHint must be usable as-is.
    class NativeMetricsStyle final : public QProxyStyle {
    public:
        using QProxyStyle::QProxyStyle;

        int pixelMetric(PixelMetric metric, const QStyleOption *option = nullptr,
                        const QWidget *widget = nullptr) const override {
            switch (metric) {
                case PM_MenuBarItemSpacing:
                case PM_MenuBarHMargin:
                    return 0;
                case PM_MenuBarPanelWidth:
                    return 2;
                default:
                    return QProxyStyle::pixelMetric(metric, option, widget);
            }
        }
    };

    probe.menuBar->setStyle(new NativeMetricsStyle);
    const auto restore = qScopeGuard([&probe] {
        probe.menuBar->setMinimumWidth(0);
        probe.menuBar->setMaximumWidth(QWIDGETSIZE_MAX);
        probe.menuBar->setStyle(nullptr);
        settleMenuBar();
    });
    settleMenuBar();
    QCOMPARE(probe.menuBar->style()->pixelMetric(QStyle::PM_MenuBarItemSpacing), 0);

    const auto menus = probe.menuBar->topLevelMenuActions();
    const auto allTitles = titles(menus);
    const int fullWidth = probe.menuBar->sizeHint().width();
    const int minWidth = probe.menuBar->minimumSizeHint().width();
    QVERIFY(fullWidth > minWidth);

    probe.setWidth(fullWidth);
    QVERIFY2(!probe.menuBar->isOverflowing(),
             qPrintable(QStringLiteral("sizeHint=%1 collapsed=%2")
                            .arg(fullWidth)
                            .arg(titles(probe.menuBar->overflowedMenuActions()).join(','))));
    QCOMPARE(probe.menuBar->actions(), menus);

    const auto expanded = presentedMenuButtons(*probe.menuBar);
    QCOMPARE(expanded.size(), menus.size());
    QVERIFY(expanded.last()->x() + expanded.last()->width() <= fullWidth);

    bool sawOverflow = false;
    for (int width = fullWidth - 4; width >= minWidth; width -= 4) {
        probe.setWidth(width);
        const auto overflowed = probe.menuBar->overflowedMenuActions();
        if (overflowed.isEmpty())
            continue;
        sawOverflow = true;
        QCOMPARE(titles(overflowed), allTitles.mid(allTitles.size() - overflowed.size()));
        const auto buttons = presentedMenuButtons(*probe.menuBar);
        QCOMPARE(buttons.size(), menus.size() - overflowed.size() + 1);
        QVERIFY(buttons.last()->x() + buttons.last()->width() <= width);
    }
    QVERIFY(sawOverflow);
}
