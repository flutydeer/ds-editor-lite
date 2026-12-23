#include "tst_application_gui.h"
#include "Interface/EditorInteraction.h"
#include "../TestSupport/EditorContextMenus.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Global/ControllerGlobal.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/TrackEditor/TrackEditorContextMenuController.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/RenderedColors.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>
#include "../TestSupport/WaveFixture.h"

#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMimeData>
#include <QQuickItemGrabResult>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTransform>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    void verifyMiddleBurst(TrackCanvasItem &canvas, const TrackCanvasItem::ClipPresentation &clip) {
        // Capture just the canvas so an embedded paste menu cannot obscure the preview.
        const auto frame = canvas.grabToImage();
        QVERIFY(frame);
        QSignalSpy ready(frame.get(), &QQuickItemGrabResult::ready);
        QTRY_VERIFY(!ready.isEmpty());
        const QImage image = frame->image();
        QVERIFY(!image.isNull());
        auto bounds = clip.viewportRect;
        bounds.setTop(clip.titleViewportRect.bottom());
        bounds.adjust(bounds.width() * 0.1, bounds.height() * 0.2, -bounds.width() * 0.1,
                      -bounds.height() * 0.2);
        const auto scale =
            QTransform::fromScale(image.width() / canvas.width(), image.height() / canvas.height());
        const auto region = scale.mapRect(bounds).toAlignedRect();
        QVERIFY(!region.isEmpty() && image.rect().contains(region));
        // Compare average colors across the burst and its two silent neighbors.
        const auto bands =
            image.copy(region).scaled(3, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const auto burst = bands.pixelColor(1, 0);
        QVERIFY(!TestSupport::nearColor(bands.pixelColor(0, 0).rgb(), burst, 12));
        QVERIFY(!TestSupport::nearColor(bands.pixelColor(2, 0).rgb(), burst, 12));
    }
}

void ApplicationGuiTests::trackContextMenuPastePreviewCancelsAndMatchesCommittedClip_data() {
    QTest::addColumn<bool>("audio");
    QTest::newRow("singing-clip") << false;
    QTest::newRow("decoded-audio-clip") << true;
}

void ApplicationGuiTests::trackContextMenuPastePreviewCancelsAndMatchesCommittedClip() {
    QFETCH(bool, audio);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    auto previousClipboard = std::make_unique<QMimeData>();
    if (const auto *mime = QApplication::clipboard()->mimeData()) {
        for (const auto &format : mime->formats())
            previousClipboard->setData(format, mime->data(format));
    }
    const auto restoreClipboard =
        qScopeGuard([&] { QApplication::clipboard()->setMimeData(previousClipboard.release()); });
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    const auto releaseAudio = qScopeGuard([&] {
        if (!audio)
            return;
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (QTest::currentTestFailed())
            files.setAutoRemove(false);
    });
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto clearInteraction = qScopeGuard([&] {
        TestSupport::cancelTrackGesture(canvas);
        canvas->clearTrackPastePreview();
    });
    Automation::NoteDraftDto note;
    note.localStart = 120;
    note.length = 480;
    note.keyIndex = 60;
    note.lyric = QStringLiteral("la");
    note.language = QStringLiteral("eng");
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Singing;
    clip.properties.name = QStringLiteral("Copied clip");
    clip.properties.start = 480;
    clip.properties.length = 960;
    clip.properties.clipLen = 960;
    clip.properties.gain = 0.625;
    if (audio) {
        clip.type = Automation::ClipDraftDto::Type::Audio;
        clip.audioPath = files.filePath(QStringLiteral("paste.wav"));
        // The trimmed interval is 125-875 ms. Only its middle third contains sound.
        QVector<float> samples(48000, 0.0f);
        for (int i = 18000; i < 30000; ++i)
            samples[i] = (i / 16) % 2 ? 0.9f : -0.9f;
        QVERIFY(TestSupport::writeWave(clip.audioPath, samples));
        clip.hasRealTimeAnchor = true;
        clip.properties.trimStartMs = 125;
        clip.properties.playLengthMs = 750;
        clip.properties.materialLengthMs = 1000;
    } else {
        clip.notes.append(note);
    }
    Automation::TrackDraftDto sourceDraft;
    sourceDraft.name = QStringLiteral("Source");
    sourceDraft.clips.append(clip);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, sourceDraft));
    Automation::TrackDraftDto destinationDraft;
    destinationDraft.name = QStringLiteral("Destination");
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, destinationDraft));
    auto *sourceTrack = context->m_appModel->tracks().at(0);
    auto *destination = context->m_appModel->tracks().at(1);
    const auto *source = *sourceTrack->clips().begin();
    QVERIFY(source);
    const auto *sourceAudio = qobject_cast<const AudioClip *>(source);
    if (audio) {
        QVERIFY(sourceAudio);
        QTRY_COMPARE(sourceAudio->audioInfo().frames, 48000);
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    } else {
        QVERIFY(qobject_cast<const SingingClip *>(source));
    }
    const auto originalSourceStart = source->start();
    auto sourceItem = TestSupport::trackClip(editor, source->id());
    QVERIFY(sourceItem);
    editor.resize(1200, 500);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2, 1));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    const auto sourcePosition = TestSupport::trackScenePoint(canvas, sourceItem->sceneBounds().center());
    QVERIFY(canvas->boundingRect().toRect().contains(sourcePosition));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, sourcePosition);
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{source->id()});
    const auto runMenu = [&](const QPoint &position, const auto &interact) {
        const auto globalPosition = canvas->mapToGlobal(position).toPoint();
        const auto scenePosition = canvas->mapToScene(position).toPoint();
        TestSupport::hoverWindowAtGlobal(editor, globalPosition);
        QContextMenuEvent event(QContextMenuEvent::Mouse, scenePosition, globalPosition);
        QApplication::sendEvent(&editor, &event);
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        QCOMPARE(TestSupport::editorContextOwner(*menu), &editor);
        interact(*menu);
    };
    runMenu(sourcePosition, [&](QQuickItem &menu) {
        auto *copy = TestSupport::editorContextAction(
            menu, EditorInteraction::commandText(EditorInteraction::Command::Copy));
        QVERIFY(copy);
        TestSupport::clickEditorContextAction(copy);
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip)));
    QCOMPARE(runtime.documentVersion(), before);
    const auto targetPosition = TestSupport::trackScenePoint(canvas, QPointF(
        TestSupport::trackSceneX(canvas, 2180), sourceItem->sceneBounds().center().y() +
                                         TracksEditorGlobal::trackHeight * canvas->scaleY()));
    QVERIFY(canvas->boundingRect().toRect().contains(targetPosition));
    const auto previewItems = [canvas] { return canvas->pastePreviewPresentations(); };
    int previewStart = -1;
    QRectF previewRect;
    const auto previewAndFinish = [&](bool commit) {
        runMenu(targetPosition, [&](QQuickItem &menu) {
            auto *paste = TestSupport::editorContextAction(menu, TrackEditorContextMenuController::tr("&Paste"));
            QVERIFY(paste);
            QVERIFY(paste->isEnabled());
            auto *pasteAction = qvariant_cast<QAction *>(paste->property("modelAction"));
            QVERIFY(pasteAction);
            QVERIFY(pasteAction->shortcut().isEmpty());
            TestSupport::hoverPopupControl(paste);
            QTRY_COMPARE(previewItems().size(), 1);
            const auto preview = previewItems().first();
            QCOMPARE(preview.trackIndex, 1);
            QCOMPARE(preview.contentLength, source->length());
            QCOMPARE(preview.type, audio ? IClip::Audio : IClip::Singing);
            QVERIFY(!preview.viewportRect.isEmpty());
            previewStart = preview.contentStartTick;
            previewRect = preview.viewportRect;
            if (commit) {
                TestSupport::clickEditorContextAction(paste);
            } else {
                QCOMPARE(runtime.documentVersion(), before);
                QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
                if (audio) {
                    verifyMiddleBurst(*canvas, preview);
                    QEvent leave(QEvent::Leave);
                    QCoreApplication::sendEvent(menu.window(), &leave);
                    QVERIFY(previewItems().isEmpty());
                }
                QTest::keyClick(menu.window(), Qt::Key_Escape);
            }
        });
    };
    previewAndFinish(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(previewItems().isEmpty());
    QCOMPARE(destination->clips().count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    previewAndFinish(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(destination->clips().count(), 1);
    QVERIFY(previewItems().isEmpty());
    const auto *pasted = *destination->clips().begin();
    QVERIFY(pasted);
    QCOMPARE(pasted->start(), previewStart);
    QCOMPARE(pasted->length(), source->length());
    QCOMPARE(pasted->gain(), source->gain());
    if (audio) {
        const auto *pastedAudio = qobject_cast<const AudioClip *>(pasted);
        QVERIFY(pastedAudio);
        QCOMPARE(pastedAudio->path(), sourceAudio->path());
        QCOMPARE(pastedAudio->trimStartMs(), sourceAudio->trimStartMs());
        QCOMPARE(pastedAudio->playLengthMs(), sourceAudio->playLengthMs());
        QCOMPARE(pastedAudio->materialLengthMs(), sourceAudio->materialLengthMs());
        QTRY_COMPARE(pastedAudio->audioInfo().frames, 48000);
    } else {
        const auto *pastedSinging = qobject_cast<const SingingClip *>(pasted);
        QVERIFY(pastedSinging);
        QCOMPARE(pastedSinging->notes().count(), 1);
        QCOMPARE((*pastedSinging->notes().begin())->localStart(), note.localStart);
        QCOMPARE((*pastedSinging->notes().begin())->lyric(), note.lyric);
    }
    const auto pastedId = pasted->id();
    const auto pastedItem = TestSupport::trackClip(editor, pastedId);
    QVERIFY(pastedItem);
    QCOMPARE(pastedItem->bounds(), previewRect);
    if (audio)
        verifyMiddleBurst(*canvas, pastedItem->presentation());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(destination->clips().count(), 0);
    QCOMPARE(sourceTrack->clips().count(), 1);
    QCOMPARE(source->start(), originalSourceStart);
    QVERIFY(!TestSupport::trackClip(editor, pastedId));
    QVERIFY(previewItems().isEmpty());
    QVERIFY(!historyManager->canUndo());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
    QVERIFY(runtime.history().redo(commandContext()));
    const auto redone = TestSupport::trackClip(editor, pastedId);
    QVERIFY(redone);
    QCOMPARE(redone->bounds(), previewRect);
    QCOMPARE(destination->clips().count(), 1);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
}
