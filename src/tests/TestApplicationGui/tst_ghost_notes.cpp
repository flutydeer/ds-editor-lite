#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "UI/Window/EditorWorkspaceHost.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QScopeGuard>
#include <algorithm>
#include <array>
#include <optional>
#include <QtTest/QTest>

void ApplicationGuiTests::ghostReferenceSwitchUpdatesTheCanvasAndKeepsInputOnTheHost() {
    TestSupport::MainWindowFixture host;
    host.show();
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto originalAppearance = settings.get().appearance;
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateAppearance({}, originalAppearance)); });
    auto appearance = originalAppearance;
    appearance.showGhostNotes = true;
    QVERIFY(runtime.settings().updateAppearance({}, appearance));
    TrackController::setActiveClip(singingClip->id());
    auto &window = *host.window;
    QVERIFY(window.setEditorPanelVisibility(false, true));
    QVERIFY(window.setPianoRollEditMode(EditorViewGlobal::DrawNote));
    QVERIFY(window.centerPianoRollAt(2040, 60));
    auto *canvas = window.editor()->clipEditorView()->pianoRollView()->canvas();
    QVERIFY(canvas && canvas->window() == &window);
    QTRY_VERIFY(canvas->isVisible() && canvas->width() > 0 && canvas->height() > 0);
    // Compare the same pitch and beat phase inside and beyond the reference note in one frame.
    const auto referenceVisible = [&]() -> std::optional<bool> {
        const auto image = window.grabWindow();
        if (image.isNull())
            return {};
        const auto sample = [&](int tick) -> std::optional<QRgb> {
            const auto local = TestSupport::pianoPoint(*canvas, tick, 60);
            const auto pixel = (canvas->mapToScene(local) * window.effectiveDevicePixelRatio()).toPoint();
            const QRect line(pixel - QPoint(3, 0), QSize(7, 1));
            if (!image.rect().contains(line))
                return {};
            std::array<QRgb, 7> samples;
            for (int i = 0; i < int(samples.size()); ++i)
                samples[i] = image.pixel(line.x() + i, line.y());
            std::sort(samples.begin(), samples.end());
            return samples[3];
        };
        const auto note = sample(2058);
        const auto background = sample(2538);
        if (!note || !background)
            return {};
        return *note != *background;
    };
    QTRY_VERIFY(referenceVisible() == false);
    Automation::TrackDraftDto referenceTrack;
    referenceTrack.name = QStringLiteral("Reference only");
    referenceTrack.colorIndex = 3;
    referenceTrack.resolveColorIndex = false;
    Automation::ClipDraftDto referenceClip;
    referenceClip.properties.length = 3840;
    referenceClip.properties.clipLen = 3840;
    Automation::NoteDraftDto note;
    note.localStart = 1920;
    note.length = 240;
    note.keyIndex = 60;
    note.lyric = QStringLiteral("la");
    note.language = QStringLiteral("eng");
    referenceClip.notes.append(note);
    referenceTrack.clips.append(referenceClip);
    const auto inserted = runtime.project().insertTrack(commandContext(), 1, referenceTrack);
    QVERIFY(inserted);
    QCOMPARE(inserted.get().affectedObjects.size(), 1);
    const auto referenceTrackId = Automation::TrackId(inserted.get().affectedObjects.first().value);
    auto *track = context->m_appModel->findTrackById(referenceTrackId.value());
    QVERIFY(track);
    QCOMPARE(track->clips().count(), 1);
    auto *reference = qobject_cast<SingingClip *>(*track->clips().begin());
    QVERIFY(reference);
    QCOMPARE(reference->notes().count(), 1);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QTRY_VERIFY(referenceVisible() == true);
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    historyManager->reset();
    const auto referenceNoteId = (*reference->notes().begin())->id();

    const auto toggle = [&](bool enabled) {
        AppOptionsDialog panel;
        TestSupport::openOptionsPage(panel, AppOptionsGlobal::Appearance);
        if (QTest::currentTestFailed())
            return;
        auto *control =
            TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("appearanceGhostNotes"));
        QVERIFY(control);
        QCOMPARE(control->property("checked").toBool(), !enabled);
        TestSupport::clickSetting(panel, control);
        QTRY_COMPARE(control->property("checked").toBool(), enabled);
        const auto updated = runtime.settings().getSettings();
        QVERIFY(updated);
        QCOMPARE(updated.get().appearance.showGhostNotes, enabled);
        panel.close();
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
    };
    toggle(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(referenceVisible() == false);
    toggle(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(referenceVisible() == true);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());

    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_VERIFY(canvas->hasActiveFocus());
    const auto point = TestSupport::pianoPoint(*canvas, 2040, 60);
    QVERIFY(canvas->contains(point));
    auto *input = &window;
    QTest::mouseClick(input, Qt::LeftButton, Qt::NoModifier,
                      input->mapFromGlobal(canvas->mapToGlobal(point)).toPoint());
    QCOMPARE(singingClip->notes().count(), 1);
    QCOMPARE(reference->notes().count(), 1);
    QCOMPARE((*reference->notes().begin())->id(), referenceNoteId);
    QCOMPARE((*reference->notes().begin())->localStart(), 1920);
    const auto *drawn = *singingClip->notes().begin();
    QCOMPARE(drawn->keyIndex(), 60);
    QVERIFY(drawn->localStart() >= 1920 && drawn->localStart() < 2160);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}
