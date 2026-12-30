#include "tst_application_gui.h"
#include "MainWindowInputs.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/ActionButtonsView.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"
#include "Utils/UiLanguageManager.h"

#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QAccessible>
#include <QAction>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QClipboard>
#include <QCursor>
#include <QMimeData>
#include <QMouseEvent>
#ifdef Q_OS_WIN
#  include <QOperatingSystemVersion>
#  include <dwmapi.h>
#endif
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSignalSpy>
#include <QQuickItem>
#include <QQmlProperty>
#include "../TestSupport/MainMenuControls.h"
#include <QQuickView>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <QScreen>
#include <QtTest/QTest>

#include <cmath>

using TestSupport::MainWindowFixture;
using TestSupport::clickPanelButton;
using TestSupport::replaceInlineText;
using TestSupport::trackNameLabel;
using TestSupport::typeTrackName;

void ApplicationGuiTests::detachedBottomPanelReattachesWithItsEditingContext_data() {
    QTest::addColumn<bool>("useNativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::detachedBottomPanelReattachesWithItsEditingContext() {
    QFETCH(bool, useNativeFrame);
    const auto committedTrackName = QStringLiteral("Arrangement");
    auto host = std::make_unique<MainWindowFixture>(MainWindowFixture::MenuPlacement::InWindow,
                                                    useNativeFrame);
    host->show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host->window;
    auto *bottom = window.editor();
    QVERIFY(bottom);
    auto *editTab = TestSupport::panelTab(*bottom->titleBar(), bottom->currentPageName());
    QVERIFY(editTab && QAccessible::queryAccessibleInterface(editTab)->state().selected);
    auto *workspace = &window;
    QVERIFY(window.setPianoRollEditMode(EditorViewGlobal::DrawPitch));
    const auto before = context->m_coreRuntime->documentVersion();
    const auto sizes = workspace->panelSizes();
    QPointer<PianoRollCanvasItem> canvas = bottom->clipEditorView()->pianoRollView()->canvas();
    QVERIFY(canvas);
    QVERIFY(canvas && canvas->isVisible());
    QCOMPARE(canvas->window(), workspace);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    QCOMPARE(detached->editor(), bottom);
    auto *floatingWorkspace = detached;
    QCOMPARE(canvas->window(), floatingWorkspace);
    QVERIFY(floatingWorkspace->editorPane()->isAncestorOf(canvas));
    QVERIFY(!workspace->editor());
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);
    auto *mix = bottom->findChild<MixConsoleView *>();
    QVERIFY(mix);
    QPointer<QQuickItem> mixer = mix->quickContent();
    QVERIFY(mixer && !mixer->isVisible());
    auto *mixTab = TestSupport::panelTab(*bottom->titleBar(), mix->tabName());
    QVERIFY(mixTab);
    QTest::mouseClick(detached, Qt::LeftButton, Qt::NoModifier, TestSupport::quickCenter(mixTab));
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    QVERIFY(mixer && mixer->isVisible());
    QCOMPARE(mixer->window(), floatingWorkspace);
    QVERIFY(!canvas->isVisible());
    QCloseEvent close;
    QGuiApplication::sendEvent(detached, &close);
    QVERIFY(!close.isAccepted());
    QVERIFY(!detached->isVisible());
    QVERIFY(bottom->quickContent()->isVisible());
    QCOMPARE(detached->editor(), nullptr);
    QCOMPARE(bottom->quickContent()->window(), &window);
    QCOMPARE(workspace->editor(), bottom);
    QCOMPARE(canvas->window(), workspace);
    QVERIFY(mixer && mixer->isVisible());
    QCOMPARE(mixer->window(), workspace);
    QVERIFY(workspace->editorPane()->isAncestorOf(canvas));
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    mixTab = TestSupport::panelTab(*bottom->titleBar(), mix->tabName());
    QVERIFY(mixTab && QAccessible::queryAccessibleInterface(mixTab)->state().selected);
    window.requestActivate();
    mixTab->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(mixTab->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Left);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QVERIFY(canvas->isVisible() && !mixer->isVisible());
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);

    // Reopening the same detached window must retain the editing state. A
    // native close request (including the macOS red button) must dock it back.
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(window.detachedPanelWindow(), detached);
    QVERIFY(detached->isVisible());
    detached->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_COMPARE(floatingWorkspace->activeFocusItem(), canvas.data());
    QSignalSpy reattach(detached, &DetachedPanelWindow::reattachRequested);
    detached->close();
    QCOMPARE(reattach.count(), 1);
    QVERIFY(!detached->isVisible());
    window.requestActivate();
    QTRY_COMPARE(workspace->activeFocusItem(), canvas.data());
    QCOMPARE(detached->editor(), nullptr);
    QCOMPARE(bottom->quickContent()->window(), &window);
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    auto *trackList = window.tracks()->trackList();
    QVERIFY(trackList);
    auto *sidebar = trackList->rootObject();
    auto *append = sidebar->findChild<QQuickItem *>(QStringLiteral("trackAppendSlotView"));
    QVERIFY(append);
    TestSupport::polishQuickLayout(*append);
    const auto visibleAppend = [&] {
        auto visible = append->mapRectToScene(append->boundingRect());
        for (auto *ancestor = append->parentItem(); ancestor; ancestor = ancestor->parentItem()) {
            if (ancestor->clip())
                visible &= ancestor->mapRectToScene(ancestor->clipRect());
        }
        return visible.intersected(QRectF(QPointF{}, window.size()));
    };
    auto blank = visibleAppend();
    // On a short screen the splitter can leave the whole footer below the sidebar viewport.
    const bool needsTrackSpace = blank.height() < 2;
    if (needsTrackSpace) {
        QVERIFY(window.setEditorPanelVisibility(true, false));
        QTRY_VERIFY((blank = visibleAppend()).height() >= 2);
    }
    const auto sidebarBlank = blank.center().toPoint();
    QVERIFY(blank.contains(sidebarBlank));
    QQuickItem *trackLabel = nullptr;
    QTRY_VERIFY((trackLabel = trackNameLabel(trackList)));
    replaceInlineText(trackLabel, TestSupport::quickCenter(trackLabel), committedTrackName);
    if (QTest::currentTestFailed())
        return;
    QTest::mouseClick(&window, Qt::LeftButton, {}, sidebarBlank);
    QTRY_COMPARE(trackLabel->property("text").toString(), committedTrackName);
    QVERIFY(!TestSupport::ClipBar::field(trackLabel));
    if (needsTrackSpace)
        QVERIFY(window.setEditorPanelVisibility(true, true));

    QVERIFY(window.setPianoRollEditMode(EditorViewGlobal::Select));
    const auto *note = singingClip->findNoteById(insertSelectedNote());
    QVERIFY(note);
    clickPanelButton(*bottom, "btnPanelDetach");
    QTRY_VERIFY(detached->isVisible() && canvas->window() == detached);
    detached->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);
    QVERIFY(canvas->setViewScale(1, 1));
    canvas->centerAt(singingClip->start() + 600, 62);
    const auto canvasPoint = [&](int offset, int key) {
        const auto local = TestSupport::pianoPoint(*canvas, singingClip->start() + offset, key);
        return canvas->mapToScene(local).toPoint();
    };
    replaceInlineText(canvas.data(), canvasPoint(600, 62), QStringLiteral("Open"));
    if (QTest::currentTestFailed())
        return;
    QTest::mouseClick(detached, Qt::LeftButton, {}, canvasPoint(960, 64));
    QTRY_COMPARE(note->lyric(), QStringLiteral("Open"));
    QTRY_COMPARE(detached->activeFocusItem(), canvas.data());
    detached->close();
    QTRY_COMPARE(canvas->window(), &window);

    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    typeTrackName(window, QStringLiteral("Uncommitted name"));
    if (QTest::currentTestFailed())
        return;
    host.reset();
    const auto *track = context->m_appModel->findTrackById(trackId.value());
    QVERIFY(track);
    QCOMPARE(track->name(), committedTrackName);
}

void ApplicationGuiTests::detachedPanelUsesReducedMainTitleBar_data() {
    QTest::addColumn<bool>("useNativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::detachedPanelUsesReducedMainTitleBar() {
    QFETCH(bool, useNativeFrame);
    TestSupport::MainWindowFixture host(MainWindowFixture::MenuPlacement::PlatformDefault,
                                       useNativeFrame);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.editor();
    QVERIFY(bottom);
    auto *mainChrome = window.titleBar();
    QVERIFY(mainChrome);
    QVERIFY(mainChrome->menuView() && mainChrome->playbackView());
    QVERIFY(mainChrome->titleComboBox() && mainChrome->actionButtonsView());

    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    QCOMPARE(detached->editor(), bottom);
    auto *chrome = detached->titleBar();
    QVERIFY(chrome);
    QVERIFY(chrome->menuView() && chrome->playbackView());
    QVERIFY(!chrome->titleComboBox());
    QVERIFY(!chrome->actionButtonsView());
    window.setTitle(QStringLiteral("Glass Piano"));
    auto *bar = chrome->quickTitleBarItem();
    auto *captionSlot = bar->property("captionSlot").value<QQuickItem *>();
    QVERIFY(captionSlot);
    auto *captionItem = captionSlot->property("control").value<QQuickItem *>();
    QCOMPARE(captionItem && captionItem->isVisible(), !useNativeFrame);
    if (!useNativeFrame) {
        QCOMPARE(captionItem->property("title").toString(), detached->title());
        QCOMPARE(captionItem->window(), detached);
        QVERIFY(captionItem->width() >= chrome->fontMetrics().horizontalAdvance(window.title()));
        QCOMPARE(captionItem->property("elide").toInt(), int(Qt::ElideRight));
        const auto *accessible = QAccessible::queryAccessibleInterface(captionItem);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::StaticText);
        QCOMPARE(accessible->text(QAccessible::Name), detached->title());

        const auto captionWidth = captionItem->width();
        const auto minimumWidth = chrome->minimumSizeHint().width();
        const QString longTitle(512, u'W');
        detached->setTitle(longTitle);
        QCOMPARE(accessible->text(QAccessible::Name), longTitle);
        QCOMPARE(captionItem->width(), captionWidth);
        QCOMPARE(chrome->minimumSizeHint().width(), minimumWidth);

        {
            const auto originalFont = QGuiApplication::font();
            const auto restoreFont = qScopeGuard([&] { QGuiApplication::setFont(originalFont); });
            auto *transportPopup = chrome->playbackView()->findChild<TransportPopupWindow *>();
            QVERIFY(transportPopup);
            auto changedFont = originalFont;
            changedFont.setItalic(!changedFont.italic());
            QGuiApplication::setFont(changedFont);
            QTRY_COMPARE(captionItem->property("titleFont").value<QFont>(), changedFont);
            QCOMPARE(chrome->menuView()->font(), changedFont);
            QCOMPARE(mainChrome->titleComboBox()->popupWindow()->property("controlFont")
                         .value<QFont>(),
                     changedFont);
            QCOMPARE(transportPopup->controlFont(), changedFont);
        }

        auto *theme = ThemeManager::instance();
        const auto previousTheme = theme->currentThemeId();
        const auto previousVariant = theme->currentVariantId();
        const auto restoreTheme = qScopeGuard([&] {
            if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
                theme->applyTheme(previousTheme, previousVariant);
        });
        for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QVERIFY(theme->applyTheme(QStringLiteral("lite"), variant));
            const QColor systemInk(variant == QStringLiteral("light") ? Qt::red : Qt::blue);
            QVERIFY(QQmlProperty::write(bar, "palette.windowText", systemInk));
            QVERIFY(QQmlProperty::write(bar, "palette.mid", systemInk));
            QVERIFY(QQmlProperty::write(bar, "palette.buttonText", systemInk));
            QCOMPARE(captionItem->property("ink").value<QColor>(),
                     theme->semanticColor(QStringLiteral("text.primary")));
            QCOMPARE(bar->property("dividerColor").value<QColor>(),
                     theme->semanticColor(QStringLiteral("border.subtle")));
            if (auto *button = chrome->quickSystemButton(WindowControl::Close))
                QCOMPARE(button->property("ink").value<QColor>(),
                         theme->semanticColor(QStringLiteral("control.foreground.default")));
        }
        UiLanguageManager language;
        QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
        language.setPreference(UiLanguageManager::SimplifiedChinese);
        QTRY_VERIFY(detached->title().endsWith(QStringLiteral("编辑")));
        QCOMPARE(accessible->text(QAccessible::Name), detached->title());
        language.setPreference(UiLanguageManager::English);
        QTRY_VERIFY(detached->title().endsWith(QStringLiteral("Edit")));
        QCOMPARE(accessible->text(QAccessible::Name), detached->title());
    }
    const auto expected = TitleBarSections::forDetachedPanel(useNativeFrame);
    QCOMPARE(chrome->quickTrafficLightArea() != nullptr, expected.trafficLightArea);
    for (auto role : {WindowControl::Minimize, WindowControl::Maximize, WindowControl::Close})
        QCOMPARE(chrome->quickSystemButton(role) != nullptr, expected.systemButtons);
    if (!expected.systemButtons) {
        // Removing the custom buttons leaves the existing stretch to align
        // transport controls at the right edge, with the usual six-pixel gap.
        auto *bar = chrome->quickTitleBarItem();
        auto *transport = chrome->playbackView()->quickTransportItem();
        QVERIFY(bar && transport && transport->window() == detached);
        QTRY_COMPARE(transport->mapRectToItem(bar, transport->boundingRect()).right(),
                     bar->width() - 6);
    }
#ifdef Q_OS_MAC
    QCOMPARE(detached->flags().testFlag(Qt::ExpandedClientAreaHint), !useNativeFrame);
    QCOMPARE(detached->flags().testFlag(Qt::NoTitleBarBackgroundHint), !useNativeFrame);
    if (!useNativeFrame) {
        QTRY_COMPARE(detached->frameMargins().top(), 0);
        QCOMPARE(chrome->quickTitleBarItem()->mapToScene(QPointF()).y(), 0);
        QCOMPARE(chrome->quickTrafficLightArea()->size(), QSizeF(74, 40));
    }
#endif

    // The panel card is inset from the window edges like the main window content.
    auto *contentHost = detached;
    auto *panel = bottom->quickContent();
    QVERIFY(contentHost && contentHost->editorPane()->isAncestorOf(panel));
    auto *title = chrome->quickTitleBarItem();
    QVERIFY(title && title->window() == panel->window());
    QTRY_COMPARE(panel->mapRectToScene(panel->boundingRect()).toRect(),
                 QRect(QPoint(), contentHost->size()).adjusted(6, qRound(title->height()), -6, -6));
}

void ApplicationGuiTests::detachedPanelIsAnIndependentTopLevelWindow() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.editor();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    // A parented top-level window is still a secondary window: Qt gives it to
    // the platform as an owned window, which loses the taskbar entry and the
    // normal z-order. These invariants are what keep that regression out.
    QCOMPARE(detached->parent(), nullptr);
    QVERIFY(detached->isTopLevel());
    QVERIFY(!window.findChild<DetachedPanelWindow *>());
    QVERIFY(QGuiApplication::topLevelWindows().contains(detached));
    QVERIFY(detached);
    QCOMPARE(detached->transientParent(), nullptr);
    QVERIFY(!detached->flags().testFlag(Qt::WindowStaysOnTopHint));

    const auto expectedTitle = [&] {
#ifdef Q_OS_WIN
        return QStringLiteral("%1 - %2").arg(window.title(), bottom->currentPageName());
#else
        return QStringLiteral("%1 — %2").arg(window.title(), bottom->currentPageName());
#endif
    };
    QCOMPARE(detached->title(), expectedTitle());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    QCOMPARE(detached->title(), expectedTitle());
}

void ApplicationGuiTests::detachedPanelRestoresSavedGeometry() {
    const auto previousGeometry = appOptions->window()->detachedPanelGeometry();
    const auto restoreGeometry = qScopeGuard([&] {
        appOptions->window()->setDetachedPanelGeometry(previousGeometry);
        appOptions->saveAndNotify(AppOptionsGlobal::Window);
    });
    auto *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen);
    const auto available = screen->availableGeometry();

    QSize expectedSize;
    {
        MainWindowFixture first;
        first.show();
        if (QTest::currentTestFailed())
            return;
        auto *bottom = first.window->editor();
        QVERIFY(bottom);
        clickPanelButton(*bottom, "btnPanelDetach");
        if (QTest::currentTestFailed())
            return;
        auto *detached = first.window->detachedPanelWindow();
        QVERIFY(detached && detached->isVisible());
        const auto client = available.adjusted(40, 60, -40, -40);
        detached->setGeometry(QRect(client.topLeft(), QSize(1000, 480).boundedTo(client.size())));
        QCoreApplication::processEvents();
        expectedSize = detached->size();
        QVERIFY(expectedSize.isValid());
        detached->close();
        QVERIFY(!detached->isVisible());
        QCOMPARE(appOptions->window()->detachedPanelGeometry(), previousGeometry);
        const auto remembered = first.window->detachedGeometry();
        QVERIFY(!remembered.isEmpty());
        appOptions->window()->setDetachedPanelGeometry(remembered);
    }
    if (QTest::currentTestFailed())
        return;

    {
        MainWindowFixture second;
        second.show();
        if (QTest::currentTestFailed())
            return;
        auto *bottom = second.window->editor();
        QVERIFY(bottom);
        clickPanelButton(*bottom, "btnPanelDetach");
        if (QTest::currentTestFailed())
            return;
        auto *detached = second.window->detachedPanelWindow();
        QVERIFY(detached && detached->isVisible());
        QTRY_COMPARE(detached->size(), expectedSize);
    }
}

void ApplicationGuiTests::detachedPanelWindowIsRegisteredForFrameEffects() {
    // MainWindowFixture uses a native frame, which is the mode where the DWM
    // border is drawn by the system instead of by QWindowKit.
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.editor();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    auto *theme = ThemeManager::instance();
    const auto previous = theme->currentThemeId();
    const auto previousVariant = theme->currentVariantId();
    const auto restore = qScopeGuard([&] {
        if (!previous.isEmpty() && !previousVariant.isEmpty())
            theme->applyTheme(previous, previousVariant);
    });
    for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
        QVERIFY(theme->applyTheme(QStringLiteral("lite"), variant));
        QTRY_COMPARE(detached->color(), theme->semanticColor(QStringLiteral("surface.window")));
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() == QStringLiteral("windows") &&
            QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11) {
            BOOL dark = FALSE;
            QVERIFY(SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(detached->winId()),
                                                    DWMWA_USE_IMMERSIVE_DARK_MODE, &dark,
                                                    sizeof(dark))));
            QCOMPARE(bool(dark), variant == QStringLiteral("dark"));
        }
#endif
    }
}

void ApplicationGuiTests::detachButtonUsesRegularFluentIcon() {
    QVERIFY(QFile::exists(QStringLiteral(":svg/icons/panel_separate_window_20_regular.svg")));
    QVERIFY(!QFile::exists(QStringLiteral(":svg/icons/panel_separate_window_20_filled.svg")));

    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *bottom = host.window->editor();
    QVERIFY(bottom);
    auto *detach = TestSupport::panelButton(*bottom, "btnPanelDetach");
    QVERIFY(detach && detach->isVisible());
    QCOMPARE(detach->window(), host.window.get());
    const auto images = detach->findChildren<QQuickItem *>();
    QVERIFY(std::any_of(images.cbegin(), images.cend(), [](const QQuickItem *item) {
        return item->property("source").toUrl().path().contains("panel_separate_window_20_regular")
               && item->property("status").toInt() == 1;
    }));
}
