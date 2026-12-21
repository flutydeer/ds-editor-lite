#include "tst_application_gui.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "../TestSupport/GuiAppFixture.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QAccessible>
#include <QAction>
#include <QGuiApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEvent>
#include <QKeySequence>
#include <QPixmap>
#include <QScopeGuard>
#include <QScreen>
#include <algorithm>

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
        auto *strip = menuBar.quickStrip();
        if (strip && strip->window() && output.mkpath(QStringLiteral("."))) {
            const auto frame = TestSupport::grabQuickItem(*strip->window(), *strip);
            QVERIFY(frame.save(output.filePath(QStringLiteral("main-menu-%1.png").arg(stage))));
        }
    }

    QList<QQuickItem *> presentedMenuButtons(MainMenuView &menuBar) {
        auto *strip = menuBar.quickStrip();
        if (!strip || !strip->isVisible() || !strip->window())
            return {};
        QList<QQuickItem *> buttons;
        for (auto *item : strip->childItems()) {
            auto *accessible = QAccessible::queryAccessibleInterface(item);
            if (item->isVisible() && accessible && accessible->role() == QAccessible::MenuItem)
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
            menuBar = fixture.window->menuView();
            overflowAction = menuBar ? menuBar->overflowAction() : nullptr;
        }

        void setWidth(int width) {
            TestSupport::resizeInlineMenu(*menuBar, width);
            settleMenuBar();
        }
    };

    QQuickItem *menuLabel(QQuickItem *row, const QString &text) {
        return TestSupport::findQuickItem(row, [&text](const QQuickItem *item) {
            return item->isVisible() && item->property("color").isValid() &&
                   item->property("text").toString() == text;
        });
    }
} // namespace

static void verifyMenuNavigation(MenuBarProbe &probe) {
    const auto restoreCursor = qScopeGuard([position = QCursor::pos()] { QCursor::setPos(position); });
    auto &bar = *probe.menuBar;
    const auto commands = bar.topLevelMenuActions();
    QVERIFY(commands.size() >= 2);
    probe.setWidth(bar.sizeHint().width());
    auto *file = QuickMenu::fromAction(commands.front());
    auto *edit = QuickMenu::fromAction(commands.at(1));
    QVERIFY(file && edit);
    auto *owner = probe.fixture.window.get();
    const auto mnemonic = QKeySequence::mnemonic(file->title());
    QQuickItem *surface = nullptr;
    const auto fileIsExposed = [&] {
        surface = bar.menuSurface(file);
        return surface && surface->window() && surface->window()->isExposed();
    };
    const auto firstFileActionIsHighlighted = [&] {
        const auto *row = TestSupport::menuRow(*surface, file->actions().front());
        return row && row->property("highlighted").toBool();
    };
    if (!mnemonic.isEmpty()) {
        QTest::keySequence(owner, mnemonic);
        QTRY_VERIFY(fileIsExposed());
        QTRY_VERIFY(firstFileActionIsHighlighted());
        QTest::keyClick(surface->window(), Qt::Key_Escape);
        QTRY_VERIFY(!bar.menuSurface(file));
    }

    // Pointer opening also covers keyboard navigation on platforms without Alt mnemonics.
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(fileIsExposed());
    for (int i = 0; i < file->actions().size() && !firstFileActionIsHighlighted(); ++i)
        QTest::keyClick(surface->window(), Qt::Key_Up);
    if (!firstFileActionIsHighlighted())
        QTest::keyClick(surface->window(), Qt::Key_Down);
    QTRY_VERIFY(firstFileActionIsHighlighted());
    QTest::keyClick(surface->window(), Qt::Key_Right);
    QTRY_VERIFY(bar.menuSurface(edit));
    QVERIFY(!bar.menuSurface(file));
    QTest::keyClick(bar.menuSurface(edit)->window(), Qt::Key_Left);
    QTRY_VERIFY(bar.menuSurface(file));
    QTest::keyClick(bar.menuSurface(file)->window(), Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(file));
    const auto previousPosition = owner->position();
    const auto bounds = owner->screen()->availableGeometry();
    owner->setY(bounds.bottom() - bar.sizeHint().height() * 2);
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    auto *grabber = bar.menuSurface(file)->window();
    auto *strip = bar.quickStrip();
    QVERIFY(strip && strip->window() == owner);
    const auto next = strip->mapToGlobal(bar.actionGeometry(edit->menuAction()).center());
    TestSupport::hoverWindowAtGlobal(*grabber, next.toPoint());
    QTRY_VERIFY(bar.menuSurface(edit));
    const auto attachedToHeading = [&] {
        const auto *pane = bar.menuSurface(edit);
        if (!pane || !pane->window())
            return false;
        const auto heading = bar.actionGeometry(edit->menuAction()).toRectF();
        const auto top = strip->mapToScene(heading.topLeft()).y();
        const auto bottom = strip->mapToScene(heading.bottomLeft()).y();
        auto *outer = pane->parentItem();
        const auto frame = outer ? outer->mapRectToScene(outer->boundingRect())
                                 : pane->mapRectToScene(pane->boundingRect());
        return qAbs(frame.top() - bottom) <= 1 || qAbs(frame.bottom() - top) <= 1;
    };
    QTRY_VERIFY(attachedToHeading());
    QTest::mouseClick(owner, Qt::LeftButton, Qt::NoModifier, owner->mapFromGlobal(next).toPoint());
    QTRY_VERIFY(!bar.menuSurface(edit));
    owner->setPosition(previousPosition);

    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(fileIsExposed());
    const auto contentHeight = surface->height();
    auto *open = bar.actionOpen();
    auto *save = bar.actionSave();
    const auto shortcut = [&](QAction *action) {
        return menuLabel(TestSupport::menuRow(*surface, action),
                         action->shortcut().toString(QKeySequence::NativeText));
    };
    QQuickItem *openShortcut = nullptr;
    QQuickItem *saveShortcut = nullptr;
    QTRY_VERIFY((openShortcut = shortcut(open)) && (saveShortcut = shortcut(save)));
    const auto right = [](const QQuickItem &label) {
        return label.mapToScene({label.implicitWidth(), 0}).x();
    };
    QVERIFY(qAbs(right(*openShortcut) - right(*saveShortcut)) <= 2);
    const auto *theme = ThemeManager::instance();
    QCOMPARE(openShortcut->property("color").value<QColor>().rgba(),
             theme->semanticColor(QStringLiteral("text.secondary")).rgba());
    auto *openRow = TestSupport::menuRow(*surface, open);
    QVERIFY(openRow);
    const auto openPoint = TestSupport::quickCenter(openRow);
    if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
        TestSupport::hoverWindowAtGlobal(*surface->window(), surface->window()->mapToGlobal(openPoint));
    else
        QTest::mouseMove(surface->window(), openPoint);
    QTRY_COMPARE(openShortcut->property("color").value<QColor>().rgba(),
                 theme->semanticColor(QStringLiteral("text.primary")).rgba());
    QTest::keyClick(surface->window(), Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(file));

    const auto entries = file->actions();
    const auto nested = std::ranges::find_if(entries, [](const QAction *action) {
        return QuickMenu::fromAction(action);
    });
    QVERIFY(nested != entries.end());
    auto *submenu = *nested;
    const auto oldLabel = submenu->text();
    auto *separator = file->addSeparator();
    auto *hidden = file->addAction(QStringLiteral("Hidden menu command"));
    hidden->setVisible(false);
    const auto restoreMenu = qScopeGuard([&] {
        delete hidden;
        delete separator;
        submenu->setText(oldLabel);
    });
    const auto labelText = QStringLiteral("A long name for a menu of recent projects");
    submenu->setText(labelText + QStringLiteral("\tR"));
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(fileIsExposed());
    QCOMPARE(surface->height(), contentHeight);
    QQuickItem *row = nullptr;
    QTRY_VERIFY(row = TestSupport::menuRow(*surface, submenu));
    auto *label = menuLabel(row, labelText);
    auto *keys = menuLabel(row, QStringLiteral("R"));
    auto *chevron = TestSupport::findQuickItem(row, [](const QQuickItem *item) {
        return item->isVisible() &&
               item->property("source").toUrl().path().contains("chevron_right");
    });
    QVERIFY(label && keys && chevron);
    QVERIFY(right(*label) + 8 <= keys->mapToScene(QPointF()).x());
    QVERIFY(right(*keys) + 8 <= chevron->mapToScene(QPointF()).x());
    QCOMPARE(keys->property("color").value<QColor>().rgba(),
             theme->semanticColor(QStringLiteral("text.secondary")).rgba());
    QTest::keyClick(surface->window(), Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(file));
}

void ApplicationGuiTests::mainMenuOverflowsFromRightToLeft() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);
    QVERIFY(probe.menuBar->overflowMenu());
    verifyMenuNavigation(probe);
    if (QTest::currentTestFailed())
        return;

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
        QCOMPARE(probe.menuBar->quickStrip()->width(), qreal(width));

        const auto overflowed = probe.menuBar->overflowedMenuActions();
        // Every collapsed entry keeps the same submenu in the overflow popup.
        for (auto *action : overflowed)
            QVERIFY(QuickMenu::fromAction(action));

        const auto current = titles(overflowed);
        // Collapse from the right. The popup keeps the original left-to-right
        // order, so each state is a suffix of the full list.
        QCOMPARE(current, allTitles.mid(allTitles.size() - current.size()));

        if (!current.isEmpty()) {
            QVERIFY(probe.menuBar->isOverflowing());
            QVERIFY(probe.menuBar->actions().contains(probe.overflowAction));
            const auto buttons = presentedMenuButtons(*probe.menuBar);
            QCOMPARE(buttons.size(), menus.size() - current.size() + 1);
            auto *more = buttons.last();
            QCOMPARE(QAccessible::queryAccessibleInterface(more)->text(QAccessible::Name),
                     probe.overflowAction->toolTip());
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

    probe.setWidth(minWidth - 1);
    QCOMPARE(probe.menuBar->actions(), QList<QAction *>{probe.overflowAction});
    QCOMPARE(probe.menuBar->overflowedMenuActions(), menus);
    auto *more = probe.menuBar->overflowMenu();
    TestSupport::openMainMenu(*probe.menuBar, *more);
    if (QTest::currentTestFailed())
        return;
    auto *surface = probe.menuBar->menuSurface(more);
    QVERIFY(surface);
    QTRY_VERIFY(std::ranges::all_of(menus, [surface](const auto *action) {
        return TestSupport::menuRow(*surface, action);
    }));
    auto &bar = *probe.menuBar;
    auto *file = QuickMenu::fromAction(menus.first());
    TestSupport::clickMenuRow(bar, *more, *menus.first());
    if (QTest::currentTestFailed())
        return;
    const auto heading = bar.quickStrip()->mapToScene(bar.actionGeometry(probe.overflowAction).center());
    QTest::mouseClick(bar.commandWindow(), Qt::LeftButton, Qt::NoModifier, heading.toPoint());
    QTRY_VERIFY(!bar.menuSurface(more) && !bar.menuSurface(file));
}

void ApplicationGuiTests::mainMenuOverflowRestoresWithoutHysteresis() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);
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
    auto *strip = probe.menuBar->quickStrip();
    QVERIFY(strip && strip->window() == &window);
    QVERIFY(!probe.menuBar->isOverflowing());

    auto *last = probe.menuBar->topLevelMenuActions().last();
    const auto originalTitle = last->text();
    const auto restore = qScopeGuard([last, originalTitle] { last->setText(originalTitle); });
    last->setText(originalTitle + QStringLiteral(" Application Preferences").repeated(12));
    QTRY_VERIFY(probe.menuBar->overflowedMenuActions().contains(last));
    const auto buttons = presentedMenuButtons(*probe.menuBar);
    QVERIFY(!buttons.isEmpty());
    auto *more = buttons.last();
    QCOMPARE(QAccessible::queryAccessibleInterface(more)->text(QAccessible::Name),
             probe.overflowAction->toolTip());
    QVERIFY(more->isVisible() && more->isEnabled());
    QVERIFY(more->x() + more->width() <= strip->width());

    last->setText(originalTitle);
    QTRY_VERIFY(!probe.menuBar->isOverflowing());
    QCOMPARE(presentedMenuButtons(*probe.menuBar).size(),
             probe.menuBar->topLevelMenuActions().size());
}

void ApplicationGuiTests::mainMenuFitsAtSizeHint() {
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    QVERIFY(probe.overflowAction);

    settleMenuBar();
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

void ApplicationGuiTests::mainMenuKeepsSubmenuAlongDiagonalPointerPath() {
    const auto restoreCursor = qScopeGuard([position = QCursor::pos()] { QCursor::setPos(position); });
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    probe.setWidth(probe.menuBar->sizeHint().width());
    auto &bar = *probe.menuBar;
    auto *file = QuickMenu::fromAction(bar.topLevelMenuActions().front());
    QVERIFY(file);
    QAction *importAction = nullptr;
    QuickMenu *importMenu = nullptr;
    for (auto *action : file->actions()) {
        auto *submenu = QuickMenu::fromAction(action);
        if (submenu && submenu->title().remove(u'&') == QStringLiteral("Import")) {
            importAction = action;
            importMenu = submenu;
            break;
        }
    }
    QVERIFY(importAction && importMenu);
    TestSupport::openMainMenu(bar, *file);
    if (QTest::currentTestFailed())
        return;
    auto *surface = bar.menuSurface(file);
    QVERIFY(surface && surface->window());
    auto *window = surface->window();
    const auto hoverAt = [&](const QPointF &scenePosition) {
        TestSupport::hoverWindowAtGlobal(*window, window->mapToGlobal(scenePosition.toPoint()));
    };
    QQuickItem *importRow = nullptr;
    QTRY_VERIFY(importRow = TestSupport::menuRow(*surface, importAction));
    hoverAt(importRow->mapToScene(importRow->boundingRect().center()));
    QTRY_VERIFY(bar.menuSurface(importMenu));
    auto *submenu = bar.menuSurface(importMenu);
    QVERIFY(submenu && submenu->window());
    QTRY_VERIFY(submenu->height() > 0 && !submenu->childItems().isEmpty());

    const QPointF start = importRow->mapToScene(importRow->boundingRect().center());
    const QPointF submenuOrigin = submenu->mapToScene(QPointF(0, 0));
    const QPointF target(submenuOrigin.x() + 12, submenuOrigin.y() + submenu->height() - 6);
    // Cross the following parent rows diagonally and dwell long enough that a
    // regular hover switch would close the open submenu.
    const QPointF crossing = start + (target - start) * 0.38;
    hoverAt(crossing);
    QTest::qWait(300);
    QVERIFY2(bar.menuSurface(importMenu), "submenu closed while crossing parent rows");
    QVERIFY(submenu->isVisible());

    hoverAt(target);
    QTest::qWait(80);
    QVERIFY2(bar.menuSurface(importMenu), "submenu closed after entering its lower edge");

    QQuickItem *newRow = nullptr;
    QTRY_VERIFY(newRow = TestSupport::menuRow(*surface, file->actions().front()));
    hoverAt(newRow->mapToScene(newRow->boundingRect().center()));
    QTRY_VERIFY(!bar.menuSurface(importMenu));
    QVERIFY(bar.menuSurface(file));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(file));
}

void ApplicationGuiTests::mainMenuHoverFollowsPointerAcrossTitleBar() {
    const auto animations = TestSupport::enableAnimationsForScope();
    MenuBarProbe probe;
    QVERIFY(probe.menuBar);
    probe.setWidth(probe.menuBar->sizeHint().width());
    auto &bar = *probe.menuBar;
    const auto actions = bar.topLevelMenuActions();
    QVERIFY(actions.size() >= 3);
    auto *strip = bar.quickStrip();
    auto *owner = probe.fixture.window.get();
    QVERIFY(strip && owner);
    auto *first = QuickMenu::fromAction(actions.first());
    QVERIFY(first);
    const auto hoverButton = [&](int index) {
        const auto global = strip->mapToGlobal(bar.actionGeometry(actions.at(index)).center());
        QMouseEvent move(QEvent::MouseMove, owner->mapFromGlobal(global), global, Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(owner, &move);
    };

    // Switching must stay responsive while the menu is still fading in.
    const auto firstGlobal = strip->mapToGlobal(bar.actionGeometry(actions.first()).center());
    QTest::mouseClick(owner, Qt::LeftButton, Qt::NoModifier,
                      owner->mapFromGlobal(firstGlobal).toPoint());
    hoverButton(actions.size() - 1);
    auto *last = QuickMenu::fromAction(actions.back());
    QVERIFY(last);
    QTRY_VERIFY(bar.menuSurface(last));
    QVERIFY(!bar.menuSurface(first));
    QTest::keyClick(owner, Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(last));

    TestSupport::openMainMenu(bar, *first);
    if (QTest::currentTestFailed())
        return;
    // Rapid traversal must leave the menu owned by the final hovered button.
    for (int i = 0; i < actions.size(); ++i)
        hoverButton(i);
    QTRY_VERIFY(bar.menuSurface(last));
    QVERIFY(!bar.menuSurface(first));
    QTest::keyClick(owner, Qt::Key_Escape);
    QTRY_VERIFY(!bar.menuSurface(last));
}
