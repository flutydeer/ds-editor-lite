#include "tst_application_gui.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "../TestSupport/QuickItems.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/SystemWindowButton.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Dialogs/Base/DialogTitleBar.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EditorWorkspaceHost.h"


#include <QAction>
#include <QAccessible>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLayoutItem>
#include <QScopeGuard>
#include <QWindow>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSignalSpy>
#include <algorithm>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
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

void ApplicationGuiTests::documentButtonsSaveAndNavigateHistory() {
    historyManager->reset();
    ActionButtonsView actions;
    actions.resize(actions.width(), 40);
    actions.show();
    QVERIFY(QTest::qWaitForWindowExposed(&actions));
    auto *strip = actions.rootObject();
    QVERIFY(strip);
    const auto save = strip->findChild<QQuickItem *>("btnSave");
    const auto undo = strip->findChild<QQuickItem *>("btnUndo");
    const auto redo = strip->findChild<QQuickItem *>("btnRedo");
    QVERIFY(save && undo && redo);
    const auto click = [&](QQuickItem *button) {
        QTest::mouseClick(&actions, Qt::LeftButton, {},
                          button->mapToScene(button->boundingRect().center()).toPoint());
    };
    QSignalSpy saved(&actions, &ActionButtonsView::saveTriggered);
    click(save);
    QCOMPARE(saved.size(), 1);
    QVERIFY(!undo->isEnabled() && !redo->isEnabled());

    const double original = context->m_appModel->timeline().tempoAt(0);
    const double edited = original + 12.5;
    QVERIFY(context->m_coreRuntime->timeline().setTempo(commandContext(), 0, edited));
    QTRY_VERIFY(undo->isEnabled());
    click(undo);
    QTRY_COMPARE(context->m_appModel->timeline().tempoAt(0), original);
    QVERIFY(!undo->isEnabled() && redo->isEnabled());
    redo->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&actions, Qt::Key_Space);
    QTRY_COMPARE(context->m_appModel->timeline().tempoAt(0), edited);
    QVERIFY(undo->isEnabled() && !redo->isEnabled());
}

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
    auto *titleBar = dialog.findChild<DialogTitleBar *>();
    QCOMPARE(titleBar == nullptr, nativeFrame);
#ifdef Q_OS_MAC
    QCOMPARE(dialog.windowFlags().testFlag(Qt::ExpandedClientAreaHint), !nativeFrame);
    QCOMPARE(dialog.windowFlags().testFlag(Qt::NoTitleBarBackgroundHint), !nativeFrame);
    QCOMPARE(dialog.testAttribute(Qt::WA_ContentsMarginsRespectsSafeArea), nativeFrame);
    if (!nativeFrame) {
        QTRY_COMPARE(dialog.contentsMargins().top(), 0);
        QCOMPARE(dialog.contentsRect().top(), 0);
        QTRY_COMPARE(titleBar->geometry().top(), 0);
        QVERIFY(dialog.windowHandle());
        QTRY_COMPARE(dialog.windowHandle()->frameMargins().top(), 0);
    }
#endif
    // The runtime capture selection must never rewrite the user's preference.
    QCOMPARE(appearance->useNativeFrame, storedFrame);
    if (titleBar) {
        auto *caption = titleBar->findChild<QQuickWidget *>(QStringLiteral("DialogTitleBarLabel"));
        QVERIFY(caption && caption->rootObject());
        QCOMPARE(caption->rootObject()->property("ink").value<QColor>(),
                 ThemeManager::instance()->semanticColor(QStringLiteral("text.emphasis")));
        const auto *accessible = QAccessible::queryAccessibleInterface(caption->rootObject());
        QVERIFY(accessible);
        const auto renamed = QStringLiteral("Renamed dialog");
        dialog.setWindowTitle(renamed);
        QTRY_COMPARE(accessible->text(QAccessible::Name), renamed);
        if (auto *close = titleBar->closeButton()) {
            const QSignalSpy rejected(&dialog, &QDialog::rejected);
            QTest::mouseClick(close, Qt::LeftButton);
            QTRY_COMPARE(rejected.size(), 1);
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

void ApplicationGuiTests::quickTitleBarResizesAndDeliversInputToNativeSections() {
    QQuickWindow window;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls.Basic as Basic
        import QtQuick.Layouts
        import "qrc:/ui" as Editor
        Editor.WindowTitleLayout {
            id: bar
            anchors.fill: parent
            Item { parent: bar.menuSlot; anchors.fill: parent; implicitWidth: 150; Layout.minimumWidth: 46 }
            Basic.Button {
                objectName: "project"
                parent: bar.selectorSlot
                anchors.fill: parent
                implicitWidth: 140
                implicitHeight: 28
                Layout.minimumWidth: 80
                checkable: true
            }
            Item { parent: bar.playbackSlot; anchors.fill: parent; implicitWidth: 90 }
        }
    )",
                      QUrl(QStringLiteral("qrc:/titleLayoutTrial.qml")));
    std::unique_ptr<QObject> instance(component.create());
    QVERIFY2(instance, qPrintable(component.errorString()));
    auto *bar = qobject_cast<QQuickItem *>(instance.get());
    auto *selector = instance->findChild<QQuickItem *>(QStringLiteral("project"));
    QVERIFY(bar && selector);
    bar->setParentItem(window.contentItem());
    auto *menu = bar->property("menuSlot").value<QQuickItem *>();
    QVERIFY(menu);
    window.resize(420, 40);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_COMPARE(selector->width(), 140);
    QCOMPARE(menu->width(), 150);
    window.resize(360, 40);
    QTRY_COMPARE(selector->width(), 100);
    QCOMPARE(menu->width(), 150);
    window.resize(300, 40);
    QTRY_COMPARE(selector->width(), 80);
    QCOMPARE(menu->width(), 110);
    const auto oldLeft = selector->mapToScene(QPointF()).x();
    bar->setProperty("mirrored", true);
    QTRY_COMPARE(selector->mapToScene(QPointF()).x(), bar->width() - selector->width() - oldLeft);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                      selector->mapToScene(selector->boundingRect().center()).toPoint());
    QTRY_VERIFY(selector->property("checked").toBool());
}

void ApplicationGuiTests::titleTextPreservesNeutralEdgesOverTheWindow() {
    TestSupport::MainWindowFixture host(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                        false);
    host.show();
    auto &window = *host.window;
    auto *bar = window.controls()->findChild<MainTitleBar *>();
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
    const auto verifyNeutralText = [](QQuickWindow &surface, const QRectF &bounds) {
        const auto frame =
            TestSupport::grabQuickRect(surface, bounds).convertToFormat(QImage::Format_RGB32);
        QVERIFY(!frame.isNull());
        bool hasText = false;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const auto pixel = frame.pixel(x, y);
                QVERIFY2(qRed(pixel) == qGreen(pixel) && qGreen(pixel) == qBlue(pixel),
                         qPrintable(QDebug::toString(QPoint(x, y))));
                hasText = hasText || qRed(pixel) > 64;
            }
        }
        QVERIFY(hasText);
    };
    verifyNeutralText(window, menuText);
    verifyNeutralText(window, projectText);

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
    verifyNeutralText(*panel, caption->mapRectToScene(captionText));
}

void ApplicationGuiTests::editorTitleBarFollowsItsQuickWindow_data() {
    QTest::addColumn<bool>("detached");
    QTest::newRow("main") << false;
    QTest::newRow("detached-piano") << true;
}

void ApplicationGuiTests::editorTitleBarFollowsItsQuickWindow() {
    QFETCH(bool, detached);
    TestSupport::MainWindowFixture fixture(TestSupport::MainWindowFixture::MenuPlacement::InWindow,
                                           false);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    EditorWorkspaceHost *workspaceHost = fixture.window.get();
    auto *chrome = workspaceHost->controls()->findChild<MainTitleBar *>();
    if (detached) {
        QVERIFY(QMetaObject::invokeMethod(fixture.window.get(), "detachBottomPanel"));
        auto *window = fixture.window->detachedPanelWindow();
        QVERIFY(window && window->isVisible());
        workspaceHost = window;
        chrome = window->titleBar();
    }
    QVERIFY(chrome && chrome->playbackView() && chrome->menuView());
    auto *bar = chrome->quickTitleBarItem();
    QVERIFY(bar);
    QVERIFY(workspaceHost->titlePane());
    QCOMPARE(bar->parentItem(), workspaceHost->titlePane());
    QCOMPARE(bar->window(), workspaceHost);
    const auto objectOwner = bar->parent();
    chrome->attachQuickPresentation(nullptr);

    QQuickView window;
    const QColor background("#688932");
    window.setColor(background);
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
    auto *workspace = window.rootObject();
    QVERIFY(workspace);
    workspace->setProperty("titleHeight", chrome->height());
    auto *slot = workspace->property("titlePane").value<QQuickItem *>();
    QVERIFY(slot);
    slot->setPosition({9.5, 3});
    window.resize(std::max(760, chrome->minimumSizeHint().width() + 70), 180);
    const auto cleanup = qScopeGuard([&] {
        chrome->attachQuickPresentation(workspaceHost->titlePane());
    });
    chrome->attachQuickPresentation(slot);
    QCOMPARE(bar->parentItem(), slot);
    QCOMPARE(bar->parent(), objectOwner);
    QCOMPARE(bar->window(), &window);
    window.setTitle(QStringLiteral("Window with editor controls"));
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    const auto loop = appStatus->loopSettings.get();
    const auto resetLoop = qScopeGuard([&] { playbackController->setLoopSettings(loop); });
    QTest::keyClick(&window, Qt::Key_L, Qt::AltModifier);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->loopSettings.get().enabled, !loop.enabled, 3000);
    QTRY_COMPARE(bar->size(), slot->size());
    window.resize(window.width() + 35, window.height());
    QTRY_COMPARE(bar->width(), qreal(window.width()));

    const auto frame = window.grabWindow();
    QVERIFY(!frame.isNull());
    QCOMPARE(frame.pixelColor((QPointF(12, 5) * frame.devicePixelRatio()).toPoint()), background);

    const auto click = [&](const QQuickItem *item, Qt::MouseButton button = Qt::LeftButton) {
        QTest::mouseClick(&window, button, Qt::NoModifier,
                          item->mapToScene(item->boundingRect().center()).toPoint());
    };
    auto *transport = chrome->playbackView()->quickTransportWidget()->rootObject();
    QVERIFY(transport && chrome->quickInteractiveItems().contains(transport));
    QCOMPARE(transport->window(), &window);
    QCOMPARE(transport->property("windowOrigin").toPointF(), transport->mapToScene(QPointF()));
    if (auto *selector = chrome->titleComboBox()) {
        auto *item = selector->rootObject();
        QVERIFY(item && chrome->quickInteractiveItems().contains(item));
        QCOMPARE(item->property("title").toString(), window.title());
        click(item);
        auto *popup = selector->popupWindow();
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(popup->transientParent(), &window);
        const auto anchor = item->mapToGlobal(QPointF(0, item->height())).toPoint();
        auto *screen = QGuiApplication::screenAt(anchor);
        QVERIFY(screen);
        const auto bounds = screen->availableGeometry();
        const auto expectedLeft = std::max(bounds.left(),
                                          std::min(anchor.x(), bounds.right() - popup->width()));
        QVERIFY(std::abs(popup->geometry().left() - expectedLeft) <= 1);
        selector->hidePopup();
        QTRY_VERIFY(!popup->isVisible());
        window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    }

    auto *tempo = transport->findChild<QQuickItem *>(QStringLiteral("elTempo"));
    QVERIFY(tempo);
    const auto activeTransportPopup = [chrome]() -> TransportPopupWindow * {
        for (auto *popup : chrome->playbackView()->findChildren<TransportPopupWindow *>()) {
            if (popup->isVisible())
                return popup;
        }
        return nullptr;
    };
    click(tempo, Qt::RightButton);
    QTRY_VERIFY(activeTransportPopup());
    QCOMPARE(activeTransportPopup()->transientParent(), &window);
    QTest::keyClick(activeTransportPopup(), Qt::Key_Escape);
    QTRY_VERIFY(!activeTransportPopup());
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);

    auto *menuBar = chrome->menuView();
    if (menuBar->isInWindowMenu()) {
        const auto commands = menuBar->topLevelMenuActions();
        QVERIFY(!commands.isEmpty());
        const auto *fileMenu = commands.front()->menu();
        QVERIFY(fileMenu);
        tempo->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(window.activeFocusItem(), tempo);
        const auto mnemonic = QKeySequence::mnemonic(commands.front()->text());
        if (mnemonic.isEmpty()) {
            const auto *strip = menuBar->quickStrip();
            const auto button = menuBar->actionGeometry(commands.front()).center();
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                              strip->mapToScene(button).toPoint());
        } else {
            QTest::keySequence(&window, mnemonic);
        }
        QTRY_VERIFY(menuBar->menuSurface(fileMenu));
        QTest::keyClick(menuBar->menuSurface(fileMenu)->window(), Qt::Key_Escape);
        QTRY_VERIFY(!menuBar->menuSurface(fileMenu));
        QTRY_COMPARE(window.activeFocusItem(), tempo);
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    }

    historyManager->reset();
    const double baseTempo = context->m_appModel->timeline().tempoAt(0);
    QVERIFY(context->m_coreRuntime->timeline().setTempo(commandContext(), 0, baseTempo + 5));
    QTest::keyClick(&window, Qt::Key_Z, Qt::ControlModifier);
    QTRY_COMPARE(context->m_appModel->timeline().tempoAt(0), baseTempo);

    if (auto *close = chrome->quickSystemButton(SystemWindowButton::Role::Close)) {
        auto edge = close->mapToScene(QPointF(close->width() - 1, close->height() / 2)).toPoint();
        edge.setX(qMin(edge.x(), window.width() - 1));
        QTest::mousePress(&window, Qt::LeftButton, {}, edge);
        const bool pressed = close->property("down").toBool();
        const QPoint outside(edge.x(), window.height() - 1);
        QTest::mouseMove(&window, outside);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, outside);
        QVERIFY(pressed);
        QVERIFY(!close->property("down").toBool());
    }

    chrome->attachQuickPresentation(workspaceHost->titlePane());
    QCOMPARE(bar->window(), workspaceHost);
    QCOMPARE(bar->parentItem(), workspaceHost->titlePane());
    auto temporarySlot = std::make_unique<QQuickItem>(workspace);
    temporarySlot->setSize(slot->size());
    chrome->attachQuickPresentation(temporarySlot.get());
    QCOMPARE(bar->window(), &window);
    temporarySlot.reset();
    chrome->attachQuickPresentation(workspaceHost->titlePane());
    QCOMPARE(bar->window(), workspaceHost);
    QCOMPARE(bar->parent(), objectOwner);
}

void ApplicationGuiTests::titleBarLayoutFollowsThePlatformMenuBar() {
    TestSupport::MainWindowFixture fixture(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault);
    fixture.show();

    auto *titleBar = fixture.window->controls()->findChild<MainTitleBar *>();
    auto *menu = fixture.window->controls()->findChild<MainMenuView *>();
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
        menu->setFixedWidth(0);
        settleLayout();
        QVERIFY(!menu->isOverflowing());
        QVERIFY(menu->overflowedMenuActions().isEmpty());
        QCOMPARE(menu->actions(), menu->topLevelMenuActions());
    }
}

void ApplicationGuiTests::titleBarDropsTheLeadingDividerWhenTheMenuLeavesTheWindow() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *titleBar = fixture.window->controls()->findChild<MainTitleBar *>();
    auto *menu = fixture.window->controls()->findChild<MainMenuView *>();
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
    // Native caption buttons can impose a minimum width larger than the selector.
    QWidget host(nullptr, Qt::FramelessWindowHint);
    auto *layout = new QHBoxLayout(&host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *combo = new TitleBarComboBox(&host);
    layout->addWidget(combo);
    layout->addStretch();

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
    QCOMPARE(combo->width(), combo->sizeHint().width());
    QVERIFY(combo->width() < combo->maximumWidth());
    QCOMPARE(combo->visibleTitle(), shortTitle);

    // A long project name stops growing at the cap, and the selector no longer
    // pins the layout to its own text width.
    const auto longTitle = QString(120, QChar(u'W'));
    combo->setTitle(longTitle);
    QCOMPARE(combo->maximumWidth(), 360);
    QCOMPARE(combo->minimumWidth(), 80);
    QCOMPARE(combo->sizeHint().width(), combo->maximumWidth());
    // The visible text elides, so the complete name stays in the tooltip.
    QCOMPARE(combo->toolTip(), longTitle);
    settleLayout();
    QCOMPARE(combo->width(), combo->maximumWidth());
    QVERIFY(isElided(combo->visibleTitle()));
    QVERIFY(combo->visibleTitle().size() < longTitle.size());

    // A narrow bar squeezes the selector instead of overflowing, down to the
    // minimum the layout is allowed to use, and the visible text shrinks with it.
    host.resize(200, 40);
    settleLayout();
    QVERIFY(combo->width() < combo->maximumWidth());
    QVERIFY(combo->width() >= combo->minimumWidth());
    const auto squeezedTitle = combo->visibleTitle();
    QVERIFY(isElided(squeezedTitle));
    QVERIFY(squeezedTitle.size() < longTitle.size());
    // The elided text fits what the left padding and the arrow leave over.
    QVERIFY(QFontMetrics(combo->font()).horizontalAdvance(squeezedTitle) <= combo->width() - 40);

    // The smallest allowed width still leaves room for a few characters and the
    // ellipsis, so the selector never turns into an empty pill.
    host.resize(combo->minimumWidth(), 40);
    settleLayout();
    QCOMPARE(combo->width(), combo->minimumWidth());
    QVERIFY(isElided(combo->visibleTitle()));
    QVERIFY(!combo->visibleTitle().isEmpty());
    QVERIFY(QFontMetrics(combo->font()).horizontalAdvance(combo->visibleTitle()) <=
            combo->minimumWidth() - 40);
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
    auto *titleBar = fixture.window->controls()->findChild<MainTitleBar *>();
    auto *menu = fixture.window->controls()->findChild<MainMenuView *>();
    QVERIFY(titleBar && menu);
    auto *combo = titleBar->titleComboBox();
    QVERIFY(combo);

    // A title wide enough to ask for the whole selector cap.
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
    QVERIFY(combo->width() < combo->sizeHint().width());
    QVERIFY(combo->width() > combo->minimumWidth());

    // The narrowest the window allows: the menu bar starts collapsing, and by
    // then the selector is already at its minimum. This is the priority rule:
    // the selector always gives way before the menu bar does.
    fixture.window->resize(fixture.window->minimumSizeHint().width(), fixture.window->height());
    settleLayout();
    QVERIFY(combo->width() >= combo->minimumWidth());
    if (menu->isOverflowing())
        QCOMPARE(combo->width(), combo->minimumWidth());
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
    auto *titleBar = fixture.window->controls()->findChild<MainTitleBar *>();
    auto *menu = fixture.window->controls()->findChild<MainMenuView *>();
    QVERIFY(titleBar && menu);
    auto *combo = titleBar->titleComboBox();
    QVERIFY(combo);

    // Every width the menu bar is handed while the bar narrows. The selector
    // must absorb the whole squeeze, so the menu bar may never be handed less
    // than its full inline width in this range, not even for one intermediate
    // layout pass. A single-pass budget keeps it from flickering in and out of
    // the overflow menu while the window is dragged.
    class WidthRecorder final : public QObject {
    public:
        explicit WidthRecorder(MainMenuView *menuBar) : m_menuBar(menuBar) {}
        bool eventFilter(QObject *watched, QEvent *event) override {
            Q_UNUSED(watched)
            if (event->type() == QEvent::Resize &&
                m_menuBar->width() < m_menuBar->sizeHint().width())
                ++squeezedPasses;
            return false;
        }
        MainMenuView *m_menuBar;
        int squeezedPasses = 0;
    } recorder(menu);
    menu->installEventFilter(&recorder);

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
        if (combo->width() <= combo->minimumWidth() + 20)
            break;
    }
    menu->removeEventFilter(&recorder);

    QCOMPARE(recorder.squeezedPasses, 0);
    QVERIFY(!menu->isOverflowing());
}

void ApplicationGuiTests::hiddenMenuBarKeepsEveryTopLevelMenuInline() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *menu = fixture.window->controls()->findChild<MainMenuView *>();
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

    // Without a width budget of its own (a platform menu bar, or the hidden
    // preview) the split must not run at all: removeAction reaches
    // QMenuBar::actionEvent, which drops the menu from the platform menu bar.
    menu->setInWindowMenu(false);
    settleLayout();

    QVERIFY(!menu->isOverflowing());
    QCOMPARE(menu->actions(), menus);
    QVERIFY(menu->overflowedMenuActions().isEmpty());
}

void ApplicationGuiTests::titleBarDoubleClickOnTheEmptyBackgroundZoomsTheWindow() {
    TestSupport::MainWindowFixture fixture;
    fixture.show();

    auto *titleBar = fixture.window->controls()->findChild<MainTitleBar *>();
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
