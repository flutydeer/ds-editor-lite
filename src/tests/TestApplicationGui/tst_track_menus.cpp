#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Global/ControllerGlobal.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/EditorContextMenus.h"
#include "UI/Views/TrackEditor/TrackEditorContextMenuController.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Dialogs/Base/Dialog.h"
#include "../TestSupport/AudioBackendFixture.h"
#include "../TestSupport/WaveFixture.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/GUI/Controls/AccentButton.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLineEdit>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QTimer>
#include <QWindow>
#include <QtTest/QTest>

#include <functional>

namespace {
    TrackControlView *trackControls(TestSupport::TrackEditorWindow &editor, int id) {
        if (const auto *list = editor.findChild<TrackListView *>())
            for (int i = 0; i < list->trackCount(); ++i)
                if (list->trackAt(i)->id() == id)
                    return list->trackAt(i);
        return nullptr;
    }

    void chooseTrackRowAction(TestSupport::TrackEditorWindow &editor, int id,
                              const QString &actionName) {
        auto *sidebar = editor.findChild<TrackListView *>();
        QVERIFY(sidebar);
        int row = 0;
        while (row < sidebar->trackCount() && sidebar->trackAt(row)->id() != id)
            ++row;
        QVERIFY(row < sidebar->trackCount());
        QTRY_VERIFY(TestSupport::sidebarRow(sidebar, row));
        auto point = TestSupport::quickCenter(TestSupport::sidebarRow(sidebar, row));
        point.setX(sidebar->rootObject()->mapToScene(QPointF(12, 0)).toPoint().x());
        QTRY_VERIFY(!QApplication::activePopupWidget());
        QTest::mouseMove(&editor, point);
        QTest::mouseClick(&editor, Qt::RightButton, Qt::NoModifier, point);
        QTRY_VERIFY2(TestSupport::popupControl(actionName), qPrintable(actionName));
        TestSupport::clickPopupControl(TestSupport::popupControl(actionName));
    }

    void chooseTrackMenu(TrackCanvasItem *surface, const QPoint &position, const QString &text) {
        QVERIFY(surface);
        QVERIFY(surface->boundingRect().contains(position));
        const auto previousCursor = QCursor::pos();
        const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
        const auto global = surface->mapToGlobal(position).toPoint();
        QCursor::setPos(global);
        const auto scene = surface->mapToScene(position).toPoint();
        QTest::mouseMove(surface->window(), scene);
        QContextMenuEvent event(QContextMenuEvent::Mouse, scene, global);
        QApplication::sendEvent(surface->window(), &event);
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        auto *selected = TestSupport::editorContextAction(*menu, text);
        QVERIFY2(selected, qPrintable(text));
        TestSupport::clickEditorContextAction(selected);
        QTRY_VERIFY(!TestSupport::editorContextMenu());
    }

    void showTrackEditor(TestSupport::TrackEditorWindow &editor, TrackCanvasItem *canvas) {
        QVERIFY(canvas);
        editor.resize(1200, 550);

        editor.show();
        editor.requestActivate();
        canvas->forceActiveFocus();
        QTRY_VERIFY(editor.isActive() && canvas->width() > 600);
        QVERIFY(canvas->setViewScale(2, 1));
        TestSupport::setTrackStart(canvas, 0);
        QCoreApplication::processEvents();
    }

    void chooseTrackAudioFile(TrackCanvasItem *surface, const QPoint &position,
                              const QString &menuText,
                              const QString &path, const bool accept,
                              const std::function<void()> &verifyPending) {
        const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        });
        QTimer chooseFile;
        chooseFile.setInterval(10);
        QElapsedTimer waiting;
        bool choseFile = false;
        QObject::connect(&chooseFile, &QTimer::timeout, surface, [&] {
            QPointer<QFileDialog> picker =
                qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!picker) {
                if (waiting.hasExpired(5000)) {
                    chooseFile.stop();
                    QFAIL("The audio file picker did not become active");
                }
                return;
            }
            chooseFile.stop();
            const auto closeOnFailure = qScopeGuard([&] {
                if (picker && QTest::currentTestFailed())
                    picker->reject();
            });
            auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            QVERIFY(name);
            QTest::mouseClick(name, Qt::LeftButton);
            QTRY_VERIFY(name->hasFocus());
            QTest::keySequence(name, QKeySequence::SelectAll);
            QApplication::clipboard()->setText(QDir::toNativeSeparators(path));
            QTest::keySequence(name, QKeySequence::Paste);
            verifyPending();
            if (QTest::currentTestFailed())
                return;
            if (accept) {
                auto *buttons = picker->findChild<QDialogButtonBox *>();
                QVERIFY(buttons);
                auto *open = buttons->button(QDialogButtonBox::Open);
                QVERIFY(open && open->isEnabled());
                QTest::mouseClick(open, Qt::LeftButton);
            } else {
                QTest::keyClick(name, Qt::Key_Escape);
            }
            choseFile = true;
        });
        waiting.start();
        chooseFile.start();
        chooseTrackMenu(surface, position, menuText);
        QTRY_VERIFY(choseFile);
        chooseFile.stop();
    }
}

void ApplicationGuiTests::trackMenusCreateCutAndDeleteWithUndo() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Existing track");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    const auto existingId = context->m_appModel->tracks().first()->id();
    auto *canvas = editor.findChild<TrackCanvasItem *>();
    showTrackEditor(editor, canvas);
    if (QTest::currentTestFailed())
        return;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    chooseTrackRowAction(editor, existingId, QStringLiteral("insertTrack"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    auto *created = context->m_appModel->tracks().at(1);
    const auto trackId = created->id();
    QVERIFY(trackId != existingId);
    QVERIFY(trackControls(editor, trackId));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);

    constexpr int start = 960;
    const auto position = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, start), TracksEditorGlobal::trackHeight * 1.5));
    chooseTrackMenu(canvas, position,
                    TrackEditorContextMenuController::tr("New singing clip"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(created->clips().count(), 1);
    auto *clip = dynamic_cast<SingingClip *>(*created->clips().begin());
    QVERIFY(clip);
    const auto clipId = clip->id();
    QCOMPARE(clip->start(), start);
    QCOMPARE(clip->length(), 7680);
    QCOMPARE(clip->clipLen(), clip->length());
    QCOMPARE(appStatus->activeClipId.get(), clipId);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);
    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    const auto clipPosition = TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    QVERIFY(canvas->boundingRect().toRect().contains(clipPosition));
    TestSupport::trackMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, clipPosition);
    chooseTrackMenu(canvas, clipPosition, TrackEditorContextMenuController::tr("Cu&t"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(created->clips().count(), 0);
    QVERIFY(!TestSupport::trackClip(editor, clipId));
    QCOMPARE(appStatus->activeClipId.get(), -1);
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(
        ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip)));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
    historyManager->undo();
    QCOMPARE(created->clips().count(), 1);
    QVERIFY(TestSupport::trackClip(editor, clipId));

    chooseTrackRowAction(editor, trackId, QStringLiteral("removeTrack"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QCOMPARE(context->m_appModel->tracks().first()->id(), existingId);
    QVERIFY(!TestSupport::trackClip(editor, clipId));
    historyManager->undo();
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(context->m_appModel->tracks().at(1)->id(), trackId);
    QVERIFY(trackControls(editor, trackId));
    QVERIFY(TestSupport::trackClip(editor, clipId));
    historyManager->undo();
    QVERIFY(!TestSupport::trackClip(editor, clipId));
    historyManager->undo();
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackAudioMenuPreparesClipOrCancels_data() {
    QTest::addColumn<bool>("accept");
    QTest::addColumn<bool>("failFirstDecode");
    QTest::newRow("open-and-decode") << true << false;
    QTest::newRow("cancel-file-picker") << false << false;
    QTest::newRow("decode-failure-then-retry") << true << true;
}

void ApplicationGuiTests::trackAudioMenuPreparesClipOrCancels() {
    QFETCH(bool, accept);
    QFETCH(bool, failFirstDecode);
    QTemporaryDir directory(dataRoot.filePath(QStringLiteral("track-audio-XXXXXX")));
    QVERIFY(directory.isValid());
    // The application owns these files until cached audio handles are released.
    directory.setAutoRemove(false);
    const auto path = directory.filePath(QStringLiteral("短音.wav"));
    const auto error = createWaveFixture(path);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Audio target");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *canvas = editor.findChild<TrackCanvasItem *>();
    showTrackEditor(editor, canvas);
    if (QTest::currentTestFailed())
        return;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeContents = TestSupport::projectSnapshot(*context->m_appModel);
    constexpr int start = 960;
    const auto chooseAudioFile = [&] {
        const auto position = TestSupport::trackScenePoint(canvas,
            QPointF(TestSupport::trackSceneX(canvas, start), TracksEditorGlobal::trackHeight * 0.5));
        chooseTrackAudioFile(canvas, position,
                             TrackEditorContextMenuController::tr("Insert audio clip..."), path,
                             accept, [&] {
                                 QCOMPARE(track->clips().count(), 0);
                                 QCOMPARE(runtime.documentVersion(), before);
                             });
    };

    QObject observations;
    bool backendReplaced = false;
    QPointer<DecodeAudioTask> failedTask;
    if (failFirstDecode) {
        connect(taskManager, &TaskManager::taskChanged, &observations,
                [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                    auto *candidate = dynamic_cast<DecodeAudioTask *>(task);
                    if (change != TaskManager::Added || !candidate || backendReplaced)
                        return;
                    backendReplaced = true;
                    failedTask = candidate;
                    delete candidate->io;
                    candidate->io = new TestSupport::UnavailableAudioBackend;
                });
    }
    chooseAudioFile();
    if (QTest::currentTestFailed())
        return;
    if (!accept) {
        QCOMPARE(track->clips().count(), 0);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(taskManager->tasks().isEmpty());
        return;
    }
    if (failFirstDecode) {
        QVERIFY(backendReplaced);
        QPointer<Dialog> failure;
        const auto findFailure = []() -> Dialog * {
            for (auto *window : QApplication::topLevelWidgets())
                if (window->isVisible() && window->windowTitle() == TrackController::tr("Error"))
                    return qobject_cast<Dialog *>(window);
            return nullptr;
        };
        QTRY_VERIFY((failure = findFailure()));
        QVERIFY(!failure->isModal());
        const auto closeFailure = qScopeGuard([&] {
            if (failure)
                failure->reject();
        });
        QCOMPARE(failure->message(), path);
        QTRY_VERIFY(!failedTask && taskManager->tasks().isEmpty());
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeContents);
        QVERIFY(!historyManager->canUndo());
        auto *close = failure->buttonBar()->findChild<AccentButton *>();
        QVERIFY(close && close->isVisible() && close->isEnabled());
        QTest::mouseClick(close, Qt::LeftButton);
        QTRY_VERIFY(!failure || !failure->isVisible());
        chooseAudioFile();
        if (QTest::currentTestFailed())
            return;
    }
    QTRY_COMPARE(track->clips().count(), 1);
    auto *audio = dynamic_cast<AudioClip *>(*track->clips().begin());
    QVERIFY(audio);
    QCOMPARE(QFileInfo(audio->path()).canonicalFilePath(), QFileInfo(path).canonicalFilePath());
    QCOMPARE(audio->audioInfo().frames, 800);
    QCOMPARE(audio->audioInfo().sampleRate, 8000);
    QCOMPARE(audio->audioInfo().channels, 1);
    QVERIFY(!audio->audioInfo().peakCache.isEmpty());
    QCOMPARE(audio->start(), start);
    QCOMPARE(audio->playLengthMs(), 100.0);
    QVERIFY(audio->hasRealTimeAnchor());
    QTRY_VERIFY(!audio->pathInfo().sha512.isEmpty());
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto id = audio->id();
    QVERIFY(TestSupport::trackClip(editor, id));
    QVERIFY(runtime.documentVersion().revision > before.revision);
    historyManager->undo();
    QCOMPARE(track->clips().count(), 0);
    QVERIFY(!TestSupport::trackClip(editor, id));
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QTRY_COMPARE(track->clips().count(), 1);
    QVERIFY(TestSupport::trackClip(editor, id));
}

void ApplicationGuiTests::trackAudioRelinkKeepsClipIdentityAndCanBeCanceled() {
    QTemporaryDir directory(dataRoot.filePath(QStringLiteral("track-relink-XXXXXX")));
    QVERIFY(directory.isValid());
    directory.setAutoRemove(false);
    const auto originalPath = directory.filePath(QStringLiteral("original.wav"));
    const auto replacementPath = directory.filePath(QStringLiteral("replacement.wav"));
    QVERIFY(TestSupport::writeWave(originalPath, QVector<float>(1600, 0.2f), 1, 8000));
    const auto error = createWaveFixture(replacementPath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    Automation::TrackDraftDto trackDraft;
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Audio;
    clipDraft.properties.name = QStringLiteral("Original audio");
    clipDraft.properties.start = 960;
    clipDraft.properties.length = 480;
    clipDraft.properties.clipLen = 480;
    clipDraft.audioPath = originalPath;
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    auto *track = context->m_appModel->tracks().first();
    auto *audio = qobject_cast<AudioClip *>(*track->clips().begin());
    QVERIFY(audio);
    const auto id = audio->id();
    QTRY_COMPARE(audio->audioInfo().frames, 1600);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    auto *canvas = editor.findChild<TrackCanvasItem *>();
    showTrackEditor(editor, canvas);
    if (QTest::currentTestFailed())
        return;
    auto item = TestSupport::trackClip(editor, id);
    QVERIFY(item);
    const auto position = TestSupport::trackScenePoint(canvas, item->sceneBounds().center());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto verifyPending = [&] {
        QCOMPARE(audio->path(), originalPath);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
        QVERIFY(!historyManager->canUndo());
    };
    chooseTrackAudioFile(canvas, position,
                         TrackEditorContextMenuController::tr("Relink Audio File..."),
                         replacementPath, false, verifyPending);
    if (QTest::currentTestFailed())
        return;
    verifyPending();
    QVERIFY(taskManager->tasks().isEmpty());
    chooseTrackAudioFile(canvas, position,
                         TrackEditorContextMenuController::tr("Relink Audio File..."),
                         replacementPath, true, verifyPending);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QTRY_VERIFY(!audio->pathInfo().sha512.isEmpty() && taskManager->tasks().isEmpty());
    QCOMPARE(audio->path(), replacementPath);
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(audio->audioInfo().sampleRate, 8000);
    QVERIFY(!audio->audioInfo().peakCache.isEmpty());
    QCOMPARE(audio->id(), id);
    QCOMPARE(audio->name(), QStringLiteral("Original audio"));
    QCOMPARE(audio->start(), 960);
    QCOMPARE(audio->length(), 480);
    QCOMPARE(audio->clipLen(), 480);
    QCOMPARE(track->clips().count(), 1);
    const auto relocated = TestSupport::projectSnapshot(*context->m_appModel);
    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_COMPARE(audio->audioInfo().frames, 1600);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QCOMPARE(audio->path(), originalPath);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QCOMPARE(audio->id(), id);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), relocated);
    QVERIFY(TestSupport::trackClip(editor, id));
}
