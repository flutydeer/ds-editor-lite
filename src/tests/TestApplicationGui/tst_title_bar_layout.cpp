#include "tst_application_gui.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Window/DetachedPanelWindow.h"
#include <QAction>
#include <QAccessible>
#include <QCoreApplication>
#include <QScopeGuard>
#include <QWindow>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <lite/GUI/Theme/ThemeManager.h>
#include <optional>
#include <QtTest/QTest>

namespace {
    void settleLayout() {
        for (int i = 0; i < 3; ++i) {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            QCoreApplication::processEvents();
        }
    }

    QQuickItem *titleControlAt(const MainTitleBar &titleBar, const QPointF &point) {
        for (auto *item : titleBar.quickInteractiveItems()) {
            if (item->isVisible() &&
                item->contains(item->mapFromItem(titleBar.quickTitleBarItem(), point)))
                return item;
        }
        return nullptr;
    }

    QQuickItem *firstSection(const MainTitleBar &titleBar) {
        return titleControlAt(titleBar, QPointF(titleBar.sections().leftMargin + 1,
                                                titleBar.height() / 2));
    }
} // namespace

void ApplicationGuiTests::dialogTitleBarFollowsFrameMode_data() {
    QTest::addColumn<bool>("storedFrame");
    QTest::addColumn<int>("forcedFrame");
    QTest::newRow("stored-native") << true << -1;
    QTest::newRow("stored-frameless") << false << -1;
    QTest::newRow("capture-native") << false << 1;
    QTest::newRow("capture-frameless") << true << 0;
}

void ApplicationGuiTests::dialogTitleBarFollowsFrameMode() {
    QFETCH(bool, storedFrame);
    QFETCH(int, forcedFrame);
    auto *appearance = appOptions->appearance();
    const auto previousFrame = appearance->useNativeFrame;
    const auto previousOverride = appearance->nativeFrameOverride;
    const auto restore = qScopeGuard([&] {
        appearance->useNativeFrame = previousFrame;
        appearance->nativeFrameOverride = previousOverride;
    });
    appearance->useNativeFrame = storedFrame;
    appearance->nativeFrameOverride = forcedFrame < 0 ? std::nullopt
                                                     : std::optional<bool>(forcedFrame != 0);
    const bool nativeFrame = appearance->effectiveUseNativeFrame();
    MessageDialog dialog(QStringLiteral("Window frame test"), QStringLiteral("Dialog content"));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    settleLayout();
    auto *titleBar = dialog.rootObject()->property("titleBar").value<QQuickItem *>();
    QVERIFY(titleBar);
    QCOMPARE(titleBar->isVisible(), !nativeFrame);
#ifdef Q_OS_MAC
    QCOMPARE(dialog.flags().testFlag(Qt::ExpandedClientAreaHint), !nativeFrame);
    QCOMPARE(dialog.flags().testFlag(Qt::NoTitleBarBackgroundHint), !nativeFrame);
    if (!nativeFrame) {
        QCOMPARE(titleBar->mapToScene(QPointF()).y(), 0);
        QTRY_COMPARE(dialog.frameMargins().top(), 0);
    }
#endif
    // The runtime capture selection must never rewrite the user's preference.
    QCOMPARE(appearance->useNativeFrame, storedFrame);
    if (!nativeFrame) {
        auto *caption = titleBar->findChild<QQuickItem *>(QStringLiteral("DialogTitleBarLabel"));
        QVERIFY(caption);
        QCOMPARE(caption->property("ink").value<QColor>(),
                 ThemeManager::instance()->semanticColor(QStringLiteral("text.emphasis")));
        const auto *accessible = QAccessible::queryAccessibleInterface(caption);
        QVERIFY(accessible);
        const auto renamed = QStringLiteral("Renamed dialog");
        dialog.setTitle(renamed);
        QCOMPARE(accessible->text(QAccessible::Name), renamed);
        auto *close = titleBar->findChild<QQuickItem *>(QStringLiteral("CloseButton"));
        if (close && close->isVisible()) {
            const QPoint center = close->mapToScene(close->boundingRect().center()).toPoint();
            const QPoint outside = caption->mapToScene(caption->boundingRect().center()).toPoint();
            QSignalSpy closed(&dialog, &QuickDialogWindow::closed);
            if (!storedFrame) {
                const auto sample = [&] {
                    const auto frame = dialog.grabWindow();
                    const QPoint at = (close->mapToScene(QPointF(6, 6)) *
                                       dialog.effectiveDevicePixelRatio()).toPoint();
                    return frame.rect().contains(at) ? frame.pixelColor(at) : QColor{};
                };
                QTest::mouseMove(&dialog, outside);
                QTRY_COMPARE(close->property("fillOpacity").toReal(), 0.0);
                const QColor idle = sample();
                QVERIFY(idle.isValid());
                QTest::mouseMove(&dialog, center);
                QTRY_COMPARE(close->property("fillOpacity").toReal(), 1.0);
                const QColor hover = sample();
                QVERIFY(hover != idle);
                QTest::mousePress(&dialog, Qt::LeftButton, Qt::NoModifier, center);
                QTRY_VERIFY(sample() != hover);
                QTest::mouseMove(&dialog, outside);
                QTest::mouseRelease(&dialog, Qt::LeftButton, Qt::NoModifier, outside);
                QVERIFY(dialog.isVisible());
                QCOMPARE(closed.size(), 0);
            }
            QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier, center);
            QTRY_COMPARE(closed.size(), 1);
            QVERIFY(!dialog.isVisible());
        }
    }
}

void ApplicationGuiTests::titleBarLayoutPlanFollowsPlatformChrome() {
    // Windows frameless: the app icon inset and the custom system buttons both
    // belong to the chrome, and the menu bar is drawn in the title bar.
    const auto frameless = TitleBarSections::forMainWindow(false, ChromePlatform::Windows);
    QVERIFY(frameless.appIconInset);
    QVERIFY(frameless.mainMenu);
    QVERIFY(frameless.systemButtons);
    QVERIFY(!frameless.trafficLightArea);
    QVERIFY(frameless.projectSelector);
    QVERIFY(frameless.documentActions);
    QVERIFY(frameless.playback);

    // macOS frameless: the platform keeps its traffic lights, so the leading
    // slot is theirs and no Windows-style button may be drawn next to them.
    const auto macFrameless = TitleBarSections::forMainWindow(false, ChromePlatform::MacOS);
    QVERIFY(!macFrameless.appIconInset);
    QVERIFY(!macFrameless.systemButtons);
    QVERIFY(macFrameless.trafficLightArea);
    // The lights sit against the window edge, so the title bar starts flush.
    QCOMPARE(macFrameless.leftMargin, 0);

    // Native frame on either platform: no leading slot, no custom buttons.
    const auto nativeFrame = TitleBarSections::forMainWindow(true, ChromePlatform::Windows);
    QVERIFY(!nativeFrame.appIconInset);
    QVERIFY(!nativeFrame.systemButtons);
    QVERIFY(!nativeFrame.trafficLightArea);

    const auto macNativeFrame = TitleBarSections::forMainWindow(true, ChromePlatform::MacOS);
    QVERIFY(!macNativeFrame.appIconInset);
    QVERIFY(!macNativeFrame.systemButtons);
    QVERIFY(!macNativeFrame.trafficLightArea);
    QCOMPARE(macNativeFrame, nativeFrame);

    QVERIFY(frameless != macFrameless);
    QVERIFY(frameless != nativeFrame);

    // Both editor windows use the same platform window controls.
    for (const auto platform : {ChromePlatform::Windows, ChromePlatform::MacOS,
                                ChromePlatform::Other}) {
        for (const bool native : {false, true}) {
            auto reduced = TitleBarSections::forMainWindow(native, platform);
            reduced.projectSelector = false;
            reduced.windowCaption = !native;
            reduced.documentActions = false;
            QCOMPARE(TitleBarSections::forDetachedPanel(native, platform), reduced);
        }
    }
}

void ApplicationGuiTests::titleTextPreservesNeutralEdgesOverTheWindow() {
    TestSupport::MainWindowFixture host(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                        false);
    host.show();
    auto &window = *host.window;
    auto *bar = window.titleBar();
    QVERIFY(bar && bar->menuView()->quickStrip() && bar->titleComboBox());
    auto *menu = bar->menuView();
    auto *strip = menu->quickStrip();
    auto *project = bar->titleComboBox()->rootObject();
    const QColor paper(Qt::black), ink(Qt::white);
    window.setColor(paper);
    strip->setProperty("surface", paper);
    strip->setProperty("activeFill", paper);
    strip->setProperty("ink", ink);
    auto colors = project->property("colors").toMap();
    for (const auto *key : {"surface", "hover", "pressed", "focus"})
        colors.insert(QString::fromLatin1(key), paper);
    colors.insert(QStringLiteral("ink"), ink);
    project->setProperty("colors", colors);
    const auto actions = menu->topLevelMenuActions();
    QVERIFY(!actions.isEmpty());
    const auto menuText = strip->mapRectToScene(menu->actionGeometry(actions.front())
                                                    .adjusted(6, 4, -6, -4));
    const auto projectText = project->mapRectToScene(project->boundingRect().adjusted(
        project->property("textInset").toInt(), 3, -project->property("arrowAreaWidth").toInt(), -3));
    const auto verifyNeutralText = [](const QImage &frame, const QRectF &bounds, qreal dpr) {
        const QRect pixels((bounds.topLeft() * dpr).toPoint(),
                           (bounds.bottomRight() * dpr).toPoint());
        QVERIFY(frame.rect().contains(pixels));
        bool hasText = false;
        for (int y = pixels.top(); y < pixels.bottom(); ++y) {
            for (int x = pixels.left(); x < pixels.right(); ++x) {
                const auto pixel = frame.pixel(x, y);
                if (qRed(pixel) != qGreen(pixel) || qGreen(pixel) != qBlue(pixel))
                    QFAIL(qPrintable(QDebug::toString(QPoint(x, y))));
                hasText = hasText || qRed(pixel) > 64;
            }
        }
        QVERIFY(hasText);
    };
    const auto mainFrame = window.grabWindow().convertToFormat(QImage::Format_RGB32);
    verifyNeutralText(mainFrame, menuText, window.effectiveDevicePixelRatio());
    verifyNeutralText(mainFrame, projectText, window.effectiveDevicePixelRatio());
    if (QTest::currentTestFailed())
        return;

    QVERIFY(QMetaObject::invokeMethod(&window, "detachBottomPanel"));
    auto *panel = window.detachedPanelWindow();
    QVERIFY(panel && QTest::qWaitForWindowExposed(panel));
    auto *slot =
        panel->titleBar()->quickTitleBarItem()->property("captionSlot").value<QQuickItem *>();
    QVERIFY(slot);
    auto *caption = slot->property("control").value<QQuickItem *>();
    QVERIFY(caption && caption->isVisible());
    panel->setColor(paper);
    caption->setProperty("surface", paper);
    caption->setProperty("ink", ink);
    const auto captionText = caption->boundingRect().adjusted(
        caption->property("leadingInset").toInt(), 3,
        -caption->property("trailingInset").toInt(), -3);
    verifyNeutralText(panel->grabWindow().convertToFormat(QImage::Format_RGB32),
                      caption->mapRectToScene(captionText), panel->effectiveDevicePixelRatio());
}

void ApplicationGuiTests::titleBarLayoutFollowsThePlatformMenuBar() {
    TestSupport::MainWindowFixture fixture(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault);
    fixture.show();

    auto *titleBar = fixture.window->titleBar();
    auto *menu = fixture.window->menuView();
    QVERIFY(titleBar);
    QVERIFY(menu);
    settleLayout();
#ifdef Q_OS_MAC
    QVERIFY(menu->isNativeMenuBar());
#endif
    const bool inWindow = !menu->isNativeMenuBar();
    QCOMPARE(titleBar->sections().mainMenu, inWindow);
    QCOMPARE(titleBar->dividerRects().size(), inWindow ? 2 : 1);
    QCOMPARE(firstSection(*titleBar),
             inWindow ? menu->quickStrip()
                      : titleBar->titleComboBox()->rootObject());
    QVERIFY(!menu->topLevelMenuActions().isEmpty());

    if (!inWindow) {
        // A global menu must retain every top-level action, regardless of widget width.
        TestSupport::resizeInlineMenu(*menu, 0);
        settleLayout();
        QVERIFY(!menu->isOverflowing());
        QVERIFY(menu->overflowedMenuActions().isEmpty());
        QCOMPARE(menu->actions(), menu->topLevelMenuActions());
    }
}

void ApplicationGuiTests::titleBarDropsTheLeadingDividerWhenTheMenuLeavesTheWindow() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *titleBar = fixture.window->titleBar();
    auto *menu = fixture.window->menuView();
    QVERIFY(titleBar);
    QVERIFY(menu);
    auto *combo = titleBar->titleComboBox();
    QVERIFY(combo);
    auto *strip = menu->quickStrip();
    auto *bar = titleBar->quickTitleBarItem();
    QVERIFY(strip && bar && combo->rootObject());
    settleLayout();

    // The fixture keeps the menu bar in the window: the leading cluster is
    // menu | combo | actions, separated by two dividers.
    QVERIFY(titleBar->sections().mainMenu);
    QVERIFY(!titleBar->quickTrafficLightArea());
    QCOMPARE(titleBar->dividerRects().size(), 2);
    for (const auto &divider : titleBar->dividerRects())
        QVERIFY(!divider.isEmpty());
    QVERIFY(strip->isVisible());
    QCOMPARE(firstSection(*titleBar), strip);
    QVERIFY(titleBar->dividerRects().first().x() >=
            strip->mapRectToItem(bar, strip->boundingRect()).right());

    // A platform that owns the menu bar removes the section. The divider that
    // used to separate the menu from the project selector has to go with it,
    // otherwise it is left alone at the leading edge.
    titleBar->setInWindowMenu(false);
    settleLayout();

    QVERIFY(!titleBar->sections().mainMenu);
    QVERIFY(!strip->isVisible());
    QCOMPARE(titleBar->dividerRects().size(), 1);
    QCOMPARE(firstSection(*titleBar), combo->rootObject());
    const auto selectorX = combo->rootObject()->mapToItem(bar, QPointF()).x();
    QVERIFY(titleBar->dividerRects().first().x() > selectorX);
    QVERIFY(selectorX >= titleBar->sections().leftMargin);

    // Restoring the section rebuilds the same chrome as before, so the toggle
    // is symmetric and safe to expose to the developer options page.
    titleBar->setInWindowMenu(true);
    settleLayout();

    QVERIFY(titleBar->sections().mainMenu);
    QVERIFY(strip->isVisible());
    QCOMPARE(titleBar->dividerRects().size(), 2);
    QCOMPARE(firstSection(*titleBar), strip);
}

void ApplicationGuiTests::titleBarComboBoxCapsAndSqueezesTheProjectTitle() {
    QQuickWindow host;
    MainTitleBar title(nullptr, &host, {.mainMenu = false, .projectSelector = true,
                                       .playback = false, .leftMargin = 0});
    title.attachQuickPresentation(host.contentItem());
    auto *combo = title.titleComboBox();
    auto *selector = combo->rootObject();
    const auto minimumWidth = combo->minimumSizeHint().width();
    constexpr int maximumWidth = 360;

    // Qt falls back to three dots when the font cannot render the single
    // ellipsis glyph, and the offscreen test font cannot.
    const auto isElided = [](const QString &visibleTitle) {
        return visibleTitle.endsWith(QChar(0x2026)) || visibleTitle.endsWith(QStringLiteral("..."));
    };

    host.resize(600, 40);
    host.show();
    settleLayout();

    // A title that needs less than the cap is shown complete at its own width.
    const auto shortTitle = QStringLiteral("Demo project");
    combo->setTitle(shortTitle);
    settleLayout();
    QCOMPARE(selector->width(), combo->sizeHint().width());
    QVERIFY(selector->width() < maximumWidth);
    QCOMPARE(combo->visibleTitle(), shortTitle);

    // A long project name stops growing at the cap, and the selector no longer
    // pins the layout to its own text width.
    const auto longTitle = QString(120, QChar(u'W'));
    combo->setTitle(longTitle);
    QCOMPARE(minimumWidth, 80);
    QCOMPARE(combo->sizeHint().width(), maximumWidth);
    auto *button = selector->findChild<QQuickItem *>(QStringLiteral("projectTitleButton"));
    auto *accessible = button ? QAccessible::queryAccessibleInterface(button) : nullptr;
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), longTitle);
    settleLayout();
    QCOMPARE(selector->width(), maximumWidth);
    QVERIFY(isElided(combo->visibleTitle()));
    QVERIFY(combo->visibleTitle().size() < longTitle.size());

    // A narrow bar squeezes the selector instead of overflowing, down to the
    // minimum the layout is allowed to use, and the visible text shrinks with it.
    host.resize(200, 40);
    settleLayout();
    QVERIFY(selector->width() < maximumWidth);
    QVERIFY(selector->width() >= minimumWidth);
    const auto squeezedTitle = combo->visibleTitle();
    QVERIFY(isElided(squeezedTitle));
    QVERIFY(squeezedTitle.size() < longTitle.size());
    // The elided text fits what the left padding and the arrow leave over.
    QVERIFY(QFontMetrics(combo->font()).horizontalAdvance(squeezedTitle) <= selector->width() - 40);

    // The smallest allowed width still leaves room for a few characters and the
    // ellipsis, so the selector never turns into an empty pill.
    host.resize(title.minimumSizeHint().width(), 40);
    settleLayout();
    QCOMPARE(selector->width(), minimumWidth);
    QVERIFY(isElided(combo->visibleTitle()));
    QVERIFY(!combo->visibleTitle().isEmpty());
    QVERIFY(QFontMetrics(combo->font()).horizontalAdvance(combo->visibleTitle()) <=
            minimumWidth - 40);
}

void ApplicationGuiTests::titleBarSelectorYieldsBeforeTheMenuBar_data() {
    QTest::addColumn<bool>("nativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::titleBarSelectorYieldsBeforeTheMenuBar() {
    QFETCH(bool, nativeFrame);
    TestSupport::MainWindowFixture fixture(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                           nativeFrame);
    fixture.show();
    auto *titleBar = fixture.window->titleBar();
    auto *menu = fixture.window->menuView();
    QVERIFY(titleBar && menu);
    auto *combo = titleBar->titleComboBox();
    QVERIFY(combo);

    // A title wide enough to ask for the whole selector cap.
    auto *selector = combo->rootObject();
    const auto minimumWidth = combo->minimumSizeHint().width();
    combo->setTitle(QString(120, QChar(u'W')));
    settleLayout();

    // The bar can be exactly as wide as its own floor plus the width the menu
    // bar can give up. At that point the menu bar is still complete and every
    // pixel of the squeeze came out of the selector.
    const auto barFloor = titleBar->minimumSizeHint().width();
    const auto menuCapacity = menu->sizeHint().width() - menu->minimumSizeHint().width();
    QVERIFY(menuCapacity > 0);
    const auto wholeMenuWidth =
        qMax(fixture.window->minimumSizeHint().width(), barFloor + menuCapacity + 40);
    fixture.window->resize(wholeMenuWidth, fixture.window->height());
    settleLayout();
    QVERIFY(!menu->isOverflowing());
    QVERIFY(menu->overflowedMenuActions().isEmpty());
    QVERIFY(selector->width() < combo->sizeHint().width());
    QVERIFY(selector->width() > minimumWidth);

    // The narrowest the window allows: the menu bar starts collapsing, and by
    // then the selector is already at its minimum. This is the priority rule:
    // the selector always gives way before the menu bar does.
    fixture.window->resize(fixture.window->minimumSizeHint().width(), fixture.window->height());
    settleLayout();
    QVERIFY(selector->width() >= minimumWidth);
    if (menu->isOverflowing())
        QCOMPARE(selector->width(), minimumWidth);

    fixture.window->resize(wholeMenuWidth, fixture.window->height());
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection =
        qScopeGuard([&] { QGuiApplication::setLayoutDirection(originalDirection); });
    QGuiApplication::setLayoutDirection(Qt::LeftToRight);
    settleLayout();
    auto *bar = titleBar->quickTitleBarItem();
    QVERIFY(bar && selector->isVisible());
    const auto left = selector->mapToItem(bar, QPointF()).x();
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QTRY_COMPARE(selector->mapToItem(bar, QPointF()).x(),
                 bar->width() - left - selector->width());
}

void ApplicationGuiTests::titleBarResizeWalkKeepsTheMenuBarWhole_data() {
    QTest::addColumn<bool>("nativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::titleBarResizeWalkKeepsTheMenuBarWhole() {
    QFETCH(bool, nativeFrame);
    TestSupport::MainWindowFixture fixture(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                           nativeFrame);
    fixture.show();
    auto *titleBar = fixture.window->titleBar();
    auto *menu = fixture.window->menuView();
    QVERIFY(titleBar && menu);
    auto *combo = titleBar->titleComboBox();
    QVERIFY(combo);

    // Every width the menu bar is handed while the bar narrows. The selector
    // must absorb the whole squeeze, so the menu bar may never be handed less
    // than its full inline width in this range, not even for one intermediate
    // layout pass. A single-pass budget keeps it from flickering in and out of
    // the overflow menu while the window is dragged.
    auto *selector = combo->rootObject();
    auto *strip = menu->quickStrip();
    QVERIFY(strip);
    int squeezedPasses = 0;
    const auto recorder = connect(strip, &QQuickItem::widthChanged, this, [&] {
        if (strip->width() < menu->sizeHint().width())
            ++squeezedPasses;
    });
    const auto disconnectRecorder = qScopeGuard([&] { disconnect(recorder); });

    combo->setTitle(QString(120, QChar(u'W')));
    settleLayout();

    const auto barFloor = titleBar->minimumSizeHint().width();
    const auto menuCapacity = menu->sizeHint().width() - menu->minimumSizeHint().width();
    const auto start = qMax(fixture.window->minimumSizeHint().width(),
                            barFloor + menuCapacity + 90);
    fixture.window->resize(start, fixture.window->height());
    settleLayout();
    QVERIFY(!menu->isOverflowing());

    // Walk the window narrower one pixel at a time, staying well above the
    // point where the selector reaches its own minimum.
    for (int step = 1; step <= 60; ++step) {
        fixture.window->resize(start - step, fixture.window->height());
        settleLayout();
        if (selector->width() <= combo->minimumSizeHint().width() + 20)
            break;
    }
    QCOMPARE(squeezedPasses, 0);
    QVERIFY(!menu->isOverflowing());
}

void ApplicationGuiTests::hiddenMenuBarKeepsEveryTopLevelMenuInline() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *menu = fixture.window->menuView();
    QVERIFY(menu);
    settleLayout();

    const auto menus = menu->topLevelMenuActions();
    QVERIFY(!menus.isEmpty());
    QCOMPARE(menu->actions(), menus);

    // An in-window menu bar collapses from the right once it loses width.
    TestSupport::resizeInlineMenu(*menu, 0);
    settleLayout();
    QVERIFY(menu->isOverflowing());
    QVERIFY(!menu->overflowedMenuActions().isEmpty());

    // Hiding the strip restores the full menu model and clears the overflow list.
    menu->setInWindowMenu(false);
    settleLayout();

    QVERIFY(!menu->isOverflowing());
    QCOMPARE(menu->actions(), menus);
    QVERIFY(menu->overflowedMenuActions().isEmpty());
}

void ApplicationGuiTests::titleBarDoubleClickOnTheEmptyBackgroundZoomsTheWindow() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *titleBar = fixture.window->titleBar();
    QVERIFY(titleBar);
    settleLayout();

    // Any pixel of the bar not covered by a child counts as background. Narrow
    // windows can squeeze the stretch between the actions and the playback
    // controls down to nothing, so search instead of assuming a fixed spot.
    const auto emptyPoint = [&] {
        const int y = titleBar->height() / 2;
        for (int x = 0; x < titleBar->width(); ++x) {
            if (!titleControlAt(*titleBar, QPointF(x, y)))
                return QPoint(x, y);
        }
        return QPoint(-1, -1);
    };

    QVERIFY(!fixture.window->windowStates().testFlag(Qt::WindowMaximized));
    const auto point = emptyPoint();
    QVERIFY(point.x() >= 0);
    // A native frame has no window agent to turn a double click on the title bar
    // into a zoom, and the platform title bar is another strip above this row,
    // so the row itself has to provide the gesture.
    auto *surface = fixture.window.get();
    const auto click = [&](const QPoint &local) {
        const auto global = titleBar->quickTitleBarItem()->mapToGlobal(local);
        QTest::mouseDClick(surface, Qt::LeftButton, Qt::NoModifier,
                          surface->mapFromGlobal(global).toPoint());
    };
    click(point);
    QTRY_VERIFY(fixture.window->windowStates().testFlag(Qt::WindowMaximized));

    settleLayout();
    const auto restorePoint = emptyPoint();
    QVERIFY(restorePoint.x() >= 0);
    click(restorePoint);
    QTRY_VERIFY(!fixture.window->windowStates().testFlag(Qt::WindowMaximized));
}
