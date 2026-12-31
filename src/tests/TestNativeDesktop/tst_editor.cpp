#include "tst_native_desktop.h"
#include "PianoEditorFixture.h"
#include "../TestSupport/RenderedColors.h"
#include <array>
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/PointerEvents.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/WaveFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollKeyboardItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollUtils.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "UI/Views/Common/TimelineItem.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/MainWindow.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"

#include <lite/GUI/Controls/Toast.h>
#include "UI/Views/Common/EditorScrollBars.h"

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QCursor>
#include <QAccessible>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QtTest/QTest>
#include <QQuickWindow>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <qpa/qwindowsysteminterface.h>

#include <algorithm>
#include <cmath>

using NativePiano::ExistingNoteFixture;
using NativePiano::resizeCanvasWindow;
using NativePiano::typeText;

void NativeDesktopTests::ghostNotesStayReadOnlyAcrossDisplayChanges() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    ExistingNoteFixture fixture;
    fixture.initialize(3840);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = fixture.runtime();
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto originalAppearance = settings.get().appearance;
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateAppearance({}, originalAppearance)); });
    auto appearance = originalAppearance;
    appearance.showGhostNotes = true;
    QVERIFY(runtime.settings().updateAppearance({}, appearance));
    Automation::NoteDraftDto note;
    note.localStart = 1920;
    note.length = 240;
    note.keyIndex = 60;
    note.lyric = QStringLiteral("la");
    note.language = QStringLiteral("eng");
    Automation::ClipDraftDto draft;
    draft.properties.length = 3840;
    draft.properties.clipLen = 3840;
    draft.notes = {note};
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Reference notes");
    track.clips = {draft};
    const auto beforeInsertFrame = fixture.submitted->size();
    const auto inserted = runtime.project().insertTrack(fixture.command(), 1, track);
    QVERIFY(inserted);
    auto *reference = qobject_cast<SingingClip *>(
        *fixture.app.context->m_appModel->tracks().at(1)->clips().begin());
    QVERIFY(reference);
    QCOMPARE(reference->notes().count(), 1);
    const auto referenceId = (*reference->notes().begin())->id();
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QTRY_VERIFY(fixture.submitted->size() > beforeInsertFrame);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.app.context->m_appModel);
    for (const bool enabled : {false, true}) {
        const auto frames = fixture.submitted->size();
        appearance.showGhostNotes = enabled;
        QVERIFY(runtime.settings().updateAppearance({}, appearance));
        QTRY_VERIFY(fixture.submitted->size() > frames);
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());

    // Moving to a higher-DPI display must keep ghost notes out of hit testing.
    auto *window = fixture.canvas->window();
    auto *screen = window->screen();
    const auto originalFactor =
        QHighDpiScaling::factor(screen) / QHighDpiScaling::factor(static_cast<QScreen *>(nullptr));
    const auto originalDpr = window->effectiveDevicePixelRatio();
    // Keep the larger native surface within the space already allocated on this screen.
    constexpr qreal scaleChange = 1.25;
    const auto logicalSize = window->size() / scaleChange;
    resizeCanvasWindow(*fixture.canvas, logicalSize);
    const auto originalFrameSize = logicalSize * originalDpr;
    QTRY_COMPARE(window->grabWindow().size(), originalFrameSize);
    const auto setDisplayFactor = [&](qreal factor) {
        QHighDpiScaling::setScreenFactor(screen, factor);
        QWindowSystemInterface::handleWindowDevicePixelRatioChanged<
            QWindowSystemInterface::SynchronousDelivery>(window);
        resizeCanvasWindow(*fixture.canvas, logicalSize);
    };
    auto restoreScale = qScopeGuard([&] { setDisplayFactor(originalFactor); });
    setDisplayFactor(originalFactor * scaleChange);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(qFuzzyCompare(window->effectiveDevicePixelRatio(), originalDpr * scaleChange));
    // A submitted scene can precede the native surface resize.
    QTRY_COMPARE(window->grabWindow().size(), logicalSize * window->effectiveDevicePixelRatio());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    fixture.canvas->setEditMode(ClipEditorGlobal::DrawNote);
    const auto position = fixture.pointFor(2040, 60);
    QVERIFY(fixture.canvas->boundingRect().toRect().contains(position));
    fixture.hoverAt(position);
    QTest::mousePress(fixture.canvas->window(), Qt::LeftButton, Qt::NoModifier, position);
    QTest::mouseRelease(fixture.canvas->window(), Qt::LeftButton, Qt::NoModifier, position);
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(fixture.clip->notes().count(), 2);
    QCOMPARE(reference->notes().count(), 1);
    QCOMPARE((*reference->notes().begin())->id(), referenceId);
    QCOMPARE((*reference->notes().begin())->localStart(), 1920);
    const auto drawn =
        std::find_if(fixture.clip->notes().begin(), fixture.clip->notes().end(),
                     [&](const Note *value) { return value->id() != fixture.noteId; });
    QVERIFY(drawn != fixture.clip->notes().end());
    QCOMPARE((*drawn)->keyIndex(), 60);
    QVERIFY((*drawn)->localStart() >= 1920 && (*drawn)->localStart() < 2160);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(fixture.command()));
    fixture.waitForFrame();
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());

    setDisplayFactor(originalFactor);
    restoreScale.dismiss();
    fixture.waitForFrame();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(qFuzzyCompare(window->effectiveDevicePixelRatio(), originalDpr));
    QTRY_COMPARE(window->grabWindow().size(), originalFrameSize);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.app.context->m_appModel), model);
}

void NativeDesktopTests::themeAndDockingPreserveBothEditorsAndTheirDocument() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.attachToApplication(), qPrintable(fixture.error));
    auto *themes = ThemeManager::instance();
    const auto previousTheme = themes->currentThemeId();
    const auto previousVariant = themes->currentVariantId();
    const auto nativeFrame = appOptions->appearance()->useNativeFrame;
    const auto detachEnabled = appOptions->developer()->enablePanelDetach;
    const auto restore = qScopeGuard([&] {
        appOptions->appearance()->useNativeFrame = nativeFrame;
        appOptions->developer()->enablePanelDetach = detachEnabled;
        if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
            themes->applyTheme(previousTheme, previousVariant);
    });
    appOptions->appearance()->useNativeFrame = true;
    appOptions->developer()->enablePanelDetach = true;
    QVERIFY2(themes->applyTheme(ThemeIds::defaultThemeId(), QStringLiteral("dark")),
             qPrintable(ThemeLoader::lastError()));
    MainWindow window;
    const auto detach = qScopeGuard([&] {
        clipController->setClip(nullptr);
        trackController->setPresentationWindow(nullptr);
        Toast::setPresentationWindow(nullptr);
    });
    auto *tracks = window.tracks()->canvas();
    auto *editor = window.editor()->clipEditorView();
    auto *piano = editor->pianoRollView()->canvas();
    auto *pianoTimeline = window.findChild<TimelineItem *>("pianoRollTimelineView");
    auto *tracksTimeline = window.findChild<TimelineItem *>("tracksTimelineView");
    QVERIFY(tracks && piano && editor && pianoTimeline && tracksTimeline);
    QSignalSpy trackFrames(tracks, &EditorCanvasItem::frameSubmitted);
    QSignalSpy pianoFrames(piano, &EditorCanvasItem::frameSubmitted);
    QSignalSpy trackErrors(tracks, &EditorCanvasItem::backendFailed);
    QSignalSpy pianoErrors(piano, &EditorCanvasItem::backendFailed);
    auto &runtime = *fixture.context->m_coreRuntime;
    const auto command = [&] {
        return Automation::CommandContext{.expected = runtime.documentVersion(),
                                          .source = Automation::InvocationSource::Test};
    };
    Automation::NoteDraftDto note;
    note.localStart = 480;
    note.length = 480;
    note.keyIndex = 60;
    note.lyric = QStringLiteral("la");
    note.language = QStringLiteral("eng");
    Automation::ClipDraftDto draft;
    draft.properties.length = 3840;
    draft.properties.clipLen = 3840;
    draft.notes = {note};
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Theme switch");
    draft.properties.name = QStringLiteral("Theme switch phrase");
    track.clips = {draft};
    QVERIFY(runtime.project().insertTrack(command(), 0, track));
    auto *clip = dynamic_cast<SingingClip *>(
        *fixture.context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(clip);
    appStatus->activeClipId = clip->id();
    TestSupport::placeWindowOnScreen(window, {1200, 900});
    window.show();
    window.raise();
    window.requestActivate();
    QVERIFY(window.setEditorPanelVisibility(true, true));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QTRY_VERIFY(window.isActive());
    QTRY_VERIFY((!trackFrames.isEmpty() && !pianoFrames.isEmpty()) || !trackErrors.isEmpty() ||
                !pianoErrors.isEmpty());
    QVERIFY(trackErrors.isEmpty() && pianoErrors.isEmpty());
    QVERIFY(window.setPianoRollScale(1, 1));
    QVERIFY(window.centerPianoRollAt(1920, 60));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*fixture.context->m_appModel);
    {
        QVERIFY(editor->setRegionVisibility(true, true));
        QVERIFY(window.setParameterForeground(ParamInfo::MouthOpening));
        QVERIFY(window.setPianoRollScale(2, 1));
        QVERIFY(window.centerPianoRollAt(1920, 60));
        auto *panel = editor->paramEditorView();
        QVERIFY(panel);
        auto *parameterCanvas = panel->canvasItem();
        QVERIFY(parameterCanvas);
        auto *viewport = parameterCanvas->window();
        QVERIFY(viewport && viewport->isVisible() && parameterCanvas->isVisible());
        const QPointF originalScale(piano->scaleX(), piano->scaleY());
        const auto originalValues = panel->viewState();
        const auto verifyTimeline = [&] {
            QCOMPARE(QPointF(piano->scaleX(), piano->scaleY()), originalScale);
            QTRY_COMPARE(parameterCanvas->scaleX(), piano->scaleX());
            const auto ticksPerPixel = (piano->endTick() - piano->startTick()) / piano->width();
            QTRY_VERIFY(std::abs(parameterCanvas->startTick() - piano->startTick()) <= ticksPerPixel);
            QCOMPARE(panel->viewState().centerRatio, originalValues.centerRatio);
            QCOMPARE(panel->viewState().verticalScale, originalValues.verticalScale);
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
            QVERIFY(!historyManager->canUndo());
            QVERIFY(!editSessionManager->hasActiveTransaction());
        };
        const auto position = parameterCanvas->mapToScene(parameterCanvas->boundingRect().center()).toPoint();
        const auto beforeWheel = piano->startTick();
        QWheelEvent wheel(position, viewport->mapToGlobal(position), QPoint(0, -80), {},
                          Qt::NoButton, Qt::ShiftModifier, Qt::ScrollUpdate, false);
        QApplication::sendEvent(viewport, &wheel);
        QTRY_VERIFY(piano->startTick() > beforeWheel);
        verifyTimeline();
        if (QTest::currentTestFailed())
            return;
        const auto fingerEditing = appOptions->general()->drawParamWithFinger;
        auto *touchDevice = QTest::createTouchDevice();
        const auto restoreInput = qScopeGuard([&] {
            QTouchEvent cancel(QEvent::TouchCancel, touchDevice);
            QApplication::sendEvent(viewport, &cancel);
            appOptions->general()->drawParamWithFinger = fingerEditing;
        });
        appOptions->general()->drawParamWithFinger = false;
        const auto beforePan = piano->startTick();
        const auto beforeFrame = pianoFrames.size();
        auto touch = QTest::touchEvent(viewport, touchDevice, false);
        touch.press(0, position).commit();
        touch.move(0, position - QPoint(24, 0)).commit();
        touch.move(0, position - QPoint(48, 0)).commit();
        QTRY_VERIFY2(piano->startTick() > beforePan, qPrintable(recentInput.join('\n')));
        touch.release(0, position - QPoint(48, 0)).commit();
        verifyTimeline();
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(pianoFrames.size() > beforeFrame);
        QVERIFY(window.setPianoRollScale(1, 1));
        QVERIFY(window.centerPianoRollAt(1920, 60));
    }
    const auto verifyEditorTheme = [&] {
        const auto background = themes->semanticColor(ThemeToken::EditorCanvasAlternate);
        for (auto *item : std::array<QQuickItem *, 2>{piano, tracks}) {
            const auto frame = TestSupport::grabQuickItem(window, *item);
            QVERIFY(!frame.isNull());
            QVERIFY(TestSupport::countColor(frame, background) > frame.width());
        }
        for (const auto *timeline : {pianoTimeline, tracksTimeline}) {
            const auto image = TestSupport::grabQuickItem(window, *timeline);
            QVERIFY(!image.isNull());
            const auto panel = themes->semanticColor(ThemeToken::SurfacePanel);
            QVERIFY(TestSupport::countColor(image, panel) > image.width());
            const auto label = themes->semanticColor(ThemeToken::EditorPlayhead);
            QVERIFY(TestSupport::countColor(image, label, 12) > 0);
        }
    };
    verifyEditorTheme();
    if (QTest::currentTestFailed())
        return;
    const auto pianoFrame = pianoFrames.size();
    const auto trackFrame = trackFrames.size();
    QVERIFY2(themes->applyTheme(QStringLiteral("lite"), QStringLiteral("light")),
             qPrintable(ThemeLoader::lastError()));
    QTRY_VERIFY(pianoFrames.size() > pianoFrame && trackFrames.size() > trackFrame);
    verifyEditorTheme();
    if (QTest::currentTestFailed())
        return;
    {
        QTemporaryDir externalThemes;
        QVERIFY(externalThemes.isValid());
        const auto themeId = themes->currentThemeId();
        const auto themeDirectory = externalThemes.filePath(themeId);
        QVERIFY(QDir().mkpath(themeDirectory));
        QFile manifest(QDir(themeDirectory).filePath(QStringLiteral("theme.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        QCOMPARE(manifest.write("{}"), qint64{2});
        manifest.close();
        const auto previousRoot = qgetenv("DS_EDITOR_THEME_DIR");
        const auto restoreRoot = [&] {
            if (previousRoot.isNull())
                qunsetenv("DS_EDITOR_THEME_DIR");
            else
                qputenv("DS_EDITOR_THEME_DIR", previousRoot);
        };
        const auto restoreThemeRoot = qScopeGuard(restoreRoot);
        QVERIFY(ThemeLoader::load(themeId, themes->currentVariantId()));
        QVERIFY(ThemeLoader::lastError().isEmpty());
        const auto originalStyle = window.color();
        QSignalSpy changed(themes, &ThemeManager::themeChanged);
        qputenv("DS_EDITOR_THEME_DIR", externalThemes.path().toUtf8());
        QTest::keyClick(&window, Qt::Key_F5, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(ThemeLoader::lastError().contains(themeDirectory));
        QCOMPARE(changed.size(), 0);
        QCOMPARE(themes->currentThemeId(), themeId);
        QCOMPARE(window.color(), originalStyle);
        verifyEditorTheme();
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
        QVERIFY(!historyManager->canUndo());
        restoreRoot();
        const auto pianoBeforeReload = pianoFrames.size();
        const auto tracksBeforeReload = trackFrames.size();
        QTest::keyClick(&window, Qt::Key_F5, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(ThemeLoader::lastError().isEmpty());
        QTRY_VERIFY(pianoFrames.size() > pianoBeforeReload &&
                    trackFrames.size() > tracksBeforeReload);
        QCOMPARE(themes->currentThemeId(), themeId);
        QCOMPARE(window.color(), originalStyle);
        verifyEditorTheme();
        if (QTest::currentTestFailed())
            return;
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QCOMPARE(appStatus->activeClipId.get(), clip->id());
    QVERIFY(!historyManager->canUndo());
    QVERIFY2(themes->applyTheme(ThemeIds::defaultThemeId(), QStringLiteral("dark")),
             qPrintable(ThemeLoader::lastError()));
    verifyEditorTheme();
    if (QTest::currentTestFailed())
        return;

    QVERIFY(window.setTrackPanelScale(2, 1));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.setPianoRollScale(3, 1));
    QVERIFY(window.centerPianoRollAt(10000, 30));
    trackController->setActiveClip(-1);
    QCOMPARE(appStatus->activeClipId.get(), -1);
    QVERIFY(window.setEditorPanelVisibility(true, false));
    QCoreApplication::processEvents();
    auto *trackItem = tracks;
    auto *trackInput = tracks->window();
    QVERIFY(trackItem && trackInput && trackItem->isVisible());
    const QPoint openPosition(qRound((2880 - tracks->startTick()) * trackItem->width() /
                                     (tracks->endTick() - tracks->startTick())),
                              qRound(0.6 * TracksEditorGlobal::trackHeight * tracks->scaleY() -
                                     tracks->logicalVisibleRect().top()));
    QVERIFY(trackItem->boundingRect().contains(openPosition));
    const auto clickedTick = tracks->startTick() + openPosition.x() *
                                                       (tracks->endTick() - tracks->startTick()) /
                                                       trackItem->width();
    const auto beforeOpenFrame = pianoFrames.size();
    const auto at = trackItem->mapToScene(openPosition).toPoint();
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, at);
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano->isVisible() &&
                piano->window() == trackItem->window());
    QTRY_VERIFY(pianoFrames.size() > beforeOpenFrame);
    QCOMPARE(appStatus->activeClipId.get(), clip->id());
    const auto opened = window.captureEditorViewState();
    QVERIFY(opened.layout.bottomPanelVisible);
    QCOMPARE(opened.layout.bottomPanelPageId, QStringLiteral("ClipEditor"));
    const auto centeredOnClick = [&] {
        return qAbs(window.captureEditorViewState().pianoRoll.centerTick - clickedTick) < 1.0;
    };
    QTRY_VERIFY2(centeredOnClick(),
                 qPrintable(QStringLiteral("Clicked tick %1, piano range %2..%3, scale %4")
                                .arg(clickedTick).arg(piano->startTick()).arg(piano->endTick())
                                .arg(piano->scaleX())));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(window.setPianoRollScale(1, 1));

    QVERIFY(editor->setEditMode(EditorViewGlobal::DrawNote));
    QVERIFY(editor->setRegionVisibility(true, false));
    window.raise();
    window.requestActivate();
    QTRY_VERIFY2(window.isActive(), qPrintable(QDebug::toString(QGuiApplication::focusWindow())));
    QTRY_VERIFY2(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll),
                 qPrintable(QDebug::toString(QGuiApplication::focusWindow())));
    const auto drawAndUndo = [&] {
        QVERIFY(window.centerPianoRollAt(1440, 60));
        auto *canvas = piano;
        auto *viewport = canvas->window();
        QVERIFY(viewport && viewport->isVisible() && canvas->isVisible());
        QTRY_VERIFY(canvas->height() > 0 && canvas->width() > 0);
        auto *owner = viewport;
        const auto position = owner->mapFromGlobal(canvas->mapToGlobal(canvas->boundingRect().center()));
        QTest::mouseClick(owner, Qt::LeftButton, Qt::NoModifier, position.toPoint());
        QCOMPARE(clip->notes().count(), 2);
        QVERIFY(runtime.history().undo(command()));
        QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
        QVERIFY(!historyManager->canUndo());
    };
    drawAndUndo();
    if (QTest::currentTestFailed())
        return;

    auto *bottom = window.editor();
    QVERIFY(bottom);
    const auto reattach = qScopeGuard([&] {
        if (auto *detached = window.detachedPanelWindow();
            detached && detached->isVisible())
            detached->close();
    });
    const auto beforeDetach = runtime.documentVersion();
    const auto beforeDetachFrame = pianoFrames.size();
    TestSupport::clickPanelButton(*bottom, "btnPanelDetach");
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    TestSupport::placeWindowOnScreen(*detached, {1000, 650});
    detached->raise();
    detached->requestActivate();
    QTRY_VERIFY(detached->isActive());
    QTRY_VERIFY(pianoFrames.size() > beforeDetachFrame);
    QCOMPARE(piano->window(), detached);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QCOMPARE(runtime.documentVersion(), beforeDetach);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QCOMPARE(appStatus->activeClipId.get(), clip->id());
    drawAndUndo();
    if (QTest::currentTestFailed())
        return;

    QVERIFY(editor->setEditMode(EditorViewGlobal::Select));
    QVERIFY(window.centerPianoRollAt(720, 60));
    const auto notePoint = TestSupport::pianoPoint(*piano, 720, 60);
    QVERIFY(piano->contains(notePoint));
    TestSupport::pianoMouseClick(piano, Qt::LeftButton, {}, notePoint);
    const auto *editedNote = *clip->notes().begin();
    const auto accessibilityWasActive = QAccessible::isActive();
    QAccessible::setActive(true);
    const auto restoreAccessibility =
        qScopeGuard([&] { QAccessible::setActive(accessibilityWasActive); });
    const auto *canvasAccessible = QAccessible::queryAccessibleInterface(piano);
    QVERIFY(canvasAccessible);
    QCOMPARE(canvasAccessible->role(), QAccessible::Canvas);
    QVERIFY(canvasAccessible->text(QAccessible::Name).contains(clip->name()));
    QVERIFY(canvasAccessible->text(QAccessible::Description).contains(editedNote->lyric()));
    QVERIFY(canvasAccessible->text(QAccessible::Description).contains(QStringLiteral("C4")));
    TestSupport::requestPianoMenu(*piano, notePoint);
    {
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        QCOMPARE(TestSupport::editorContextOwner(*menu), detached);
    }
    detached->requestActivate();
    QTRY_VERIFY(detached->isActive());
    const auto noteScenePoint = piano->mapToScene(notePoint).toPoint();
    QTest::mouseDClick(detached, Qt::LeftButton, {}, noteScenePoint);
    auto *field = piano->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    QVERIFY(field);
    QTRY_VERIFY(field->hasActiveFocus());
    QTest::keySequence(detached, QKeySequence::SelectAll);
    typeText(detached, QStringLiteral("detached lyric"));
    QTest::keyClick(detached, Qt::Key_Return);
    QCOMPARE(editedNote->lyric(), QStringLiteral("detached lyric"));
    QVERIFY(runtime.history().undo(command()));
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QVERIFY(editor->setEditMode(EditorViewGlobal::DrawNote));

    const auto beforeDock = runtime.documentVersion();
    const auto beforeDockFrame = pianoFrames.size();
    detached->close();
    QVERIFY(!detached->isVisible());
    QVERIFY(bottom->quickContent()->isVisible());
    window.raise();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTRY_VERIFY(pianoFrames.size() > beforeDockFrame);
    QCOMPARE(piano->window(), &window);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QCOMPARE(runtime.documentVersion(), beforeDock);
    QCOMPARE(TestSupport::projectSnapshot(*fixture.context->m_appModel), model);
    QCOMPARE(appStatus->activeClipId.get(), clip->id());
    drawAndUndo();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(trackErrors.isEmpty() && pianoErrors.isEmpty());
}

void NativeDesktopTests::trackWaveformAndTitleStayAlignedAtHighZoom() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("This interaction requires a native window");
    GuiDocumentFixture fixture;
    QVERIFY2(fixture.attachToApplication(), qPrintable(fixture.error));
    const auto path = fixture.directory.filePath(QStringLiteral("waveform.wav"));
    QVector<float> samples(48000);
    for (int i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float>(0.5 * std::sin(i * 0.05));
    QVERIFY(TestSupport::writeWave(path, samples));

    // Both placements show the same samples and have the same phase on the bar grid.
    constexpr int farStart = 96000;
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.audioPath = path;
    clip.properties.name = QStringLiteral("Vocals");
    clip.properties.length = clip.properties.clipLen = 960;
    clip.properties.materialLengthMs = clip.properties.playLengthMs = 1000;
    Automation::TrackDraftDto track;
    track.clips.append(clip);
    clip.properties.start = farStart;
    track.clips.append(clip);
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {track};
    auto &runtime = *fixture.context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument({.expected = runtime.documentVersion(),
                                                   .source = Automation::InvocationSource::Test},
                                                  document));
    for (const auto *modelClip : fixture.context->m_appModel->tracks().first()->clips()) {
        const auto *audio = qobject_cast<const AudioClip *>(modelClip);
        QVERIFY(audio);
        QTRY_COMPARE(audio->audioInfo().frames, samples.size());
    }

    TestSupport::TrackCanvasWindow surface;
    auto &canvas = surface.canvas();
    TestSupport::placeWindowOnScreen(surface, {800, 320});
    surface.show();
    QVERIFY(QTest::qWaitForWindowExposed(&surface));
    constexpr auto localTick = 253.0;
    QVERIFY(canvas.setViewScale(10000, 2));
    QCOMPARE(canvas.scaleX(), 10000.0);
    QVERIFY(canvas.centerAt(localTick, 0));
    const auto referenceTick = canvas.viewState().centerTick;
    const auto reference = canvas.window()->grabWindow();
    QVERIFY(!reference.isNull());
    const auto dpr = canvas.window()->effectiveDevicePixelRatio();
    const auto titleBottom = qRound(EditorItemGeometry::clipTitleHeight * dpr);
    const QRect title(0, qRound(2 * dpr), qRound(150 * dpr), titleBottom - qRound(4 * dpr));
    const QRect waveform(qRound(8 * dpr), titleBottom + qRound(3 * dpr),
                         reference.width() - qRound(16 * dpr),
                         qRound(2 * TracksEditorGlobal::trackHeight * dpr) - titleBottom -
                             qRound(6 * dpr));
    const auto hasInk = [&](const QRect &region) {
        auto blank = reference.copy(region);
        blank.fill(reference.pixelColor(region.topLeft()));
        return reference.copy(region) != blank;
    };
    QVERIFY(hasInk(title));
    QVERIFY(hasInk(waveform));

    QVERIFY(canvas.centerAt(farStart + localTick, 0));
    QCOMPARE(canvas.viewState().centerTick, farStart + referenceTick);
    const auto direct = canvas.window()->grabWindow();
    QCOMPARE(direct.copy(waveform), reference.copy(waveform));
    QCOMPARE(direct.copy(title), reference.copy(title));
    QVERIFY(canvas.setViewScale(0.0001, 2));
    QVERIFY(!canvas.window()->grabWindow().isNull());
    QVERIFY(canvas.setViewScale(9999, 2));
    QVERIFY(canvas.centerAt(farStart + localTick, 0));
    QCOMPARE(canvas.window()->grabWindow().copy(title), reference.copy(title));
    QVERIFY(canvas.setViewScale(10000, 2));
    QVERIFY(canvas.centerAt(farStart + localTick, 0));
    const auto roundTrip = canvas.window()->grabWindow();
    QCOMPARE(roundTrip.copy(waveform), reference.copy(waveform));
    QCOMPARE(roundTrip.copy(title), reference.copy(title));
}
