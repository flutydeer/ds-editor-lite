#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/EditorViewController.h"
#include "Controller/TrackController.h"
#include "Global/ControllerGlobal.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Clip/ClipPropertiesDialog.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include "UI/Views/TrackEditor/TrackEditorContextMenuController.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "Interface/EditorInteraction.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "../TestSupport/AudioBackendFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/History/HistoryManager.h>
#include <lite/GUI/Utils/VolumeUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QInputMethodEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QPointer>
#include <QScopeGuard>
#include <QTimer>
#include <QWindow>
#include <QtTest/QTest>

#include <functional>

namespace {
    TrackControlView *trackControls(TestSupport::TrackEditorWindow &editor, int id) {
        if (const auto *list = editor.editor().trackList())
            for (int i = 0; i < list->trackCount(); ++i)
                if (list->trackAt(i)->id() == id)
                    return list->trackAt(i);
        return nullptr;
    }

    void chooseTrackRowAction(TestSupport::TrackEditorWindow &editor, int id,
                              const QString &actionName) {
        auto *sidebar = editor.editor().trackList();
        QVERIFY(sidebar);
        int row = 0;
        while (row < sidebar->trackCount() && sidebar->trackAt(row)->id() != id)
            ++row;
        QVERIFY(row < sidebar->trackCount());
        QTRY_VERIFY(TestSupport::sidebarRow(sidebar, row));
        auto point = TestSupport::quickCenter(TestSupport::sidebarRow(sidebar, row));
        point.setX(sidebar->rootObject()->mapToScene(QPointF(12, 0)).toPoint().x());
        QTest::mouseMove(&editor, point);
        QTest::mouseClick(&editor, Qt::RightButton, Qt::NoModifier, point);
        QTRY_VERIFY2(TestSupport::popupControl(actionName), qPrintable(actionName));
        TestSupport::clickPopupControl(TestSupport::popupControl(actionName));
    }

    template <typename Interact>
    void withTrackMenu(TrackCanvasItem *surface, const QPoint &position, Interact interact) {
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
        {
            const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
            QQuickItem *menu = nullptr;
            QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
            interact(*menu);
        }
        QTRY_VERIFY(!TestSupport::editorContextMenu());
    }

    void chooseTrackMenu(TrackCanvasItem *surface, const QPoint &position, const QString &text) {
        withTrackMenu(surface, position, [&](QQuickItem &menu) {
            auto *selected = TestSupport::editorContextAction(menu, text);
            QVERIFY2(selected, qPrintable(text));
            TestSupport::clickEditorContextAction(selected);
        });
    }

    Automation::ClipDraftDto singingClipDraft(const QString &name, int start, int length,
                                              bool mute = false) {
        Automation::ClipDraftDto clip;
        clip.type = Automation::ClipDraftDto::Type::Singing;
        clip.properties.name = name;
        clip.properties.start = start;
        clip.properties.length = length;
        clip.properties.clipLen = length;
        clip.properties.mute = mute;
        return clip;
    }

    std::optional<QPoint> clipMenuPoint(TestSupport::TrackEditorWindow &editor,
                                        TrackCanvasItem *canvas, int clipId) {
        const auto clip = TestSupport::trackClip(editor, clipId);
        if (!clip)
            return std::nullopt;
        return TestSupport::trackScenePoint(canvas, clip->sceneBounds().center());
    }

    void appendMenuRowTexts(QQuickItem &menu, QStringList &rows) {
        for (auto *item : menu.childItems()) {
            if (item->objectName() == QStringLiteral("applicationMenuAction"))
                rows.append(item->property("text").toString());
            else if (item->property("rowHeight").isValid())
                rows.append(QStringLiteral("<separator>"));
            appendMenuRowTexts(*item, rows);
        }
    }

    QStringList menuRowTexts(QQuickItem &menu) {
        QStringList rows;
        appendMenuRowTexts(menu, rows);
        return rows;
    }

    ClipPropertiesDialog *visibleClipPropertiesDialog() {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *dialog = qobject_cast<ClipPropertiesDialog *>(window);
            if (dialog && dialog->isVisible())
                return dialog;
        }
        return nullptr;
    }

    template <typename Interact>
    void withClipPropertiesDialog(TestSupport::TrackEditorWindow &editor, TrackCanvasItem *canvas,
                                  const QPoint &position, Interact interact) {
        withTrackMenu(canvas, position, [&](QQuickItem &menu) {
            auto *properties = TestSupport::editorContextAction(
                menu, TrackEditorContextMenuController::tr("Properties..."));
            QVERIFY(properties && properties->isEnabled());
            TestSupport::clickEditorContextAction(properties);
        });
        ClipPropertiesDialog *dialog = nullptr;
        QTRY_VERIFY((dialog = visibleClipPropertiesDialog()));
        QTRY_VERIFY(dialog->isExposed());
        const QPointer<ClipPropertiesDialog> guard(dialog);
        const auto closeDialog = qScopeGuard([guard] {
            if (guard && guard->isVisible())
                guard->reject();
        });
        interact(*dialog);
        QTRY_VERIFY(!guard || !guard->isVisible());
        QTRY_VERIFY(guard.isNull());
    }

    void editClipGain(ClipPropertiesDialog &dialog, QQuickItem *field, const QString &text,
                      Qt::Key finish) {
        QVERIFY(field);
        field->forceActiveFocus();
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keySequence(&dialog, QKeySequence::SelectAll);
        QInputMethodEvent input;
        input.setCommitString(text);
        QApplication::sendEvent(field, &input);
        QCOMPARE(field->property("text").toString(), text);
        QTest::keyClick(&dialog, finish);
    }

    QQuickItem *namedItem(QQuickItem &root, const char *name) {
        return TestSupport::findQuickItem(&root, [name](QQuickItem *item) {
            return item->objectName() == QLatin1String(name);
        });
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
        bool choseFile = false;
        TestSupport::FilePickerResponse chooseFile([&](QQuickWindow &picker) {
            verifyPending();
            if (QTest::currentTestFailed())
                return;
            if (accept)
                TestSupport::enterFilePath(picker, path);
            else
                picker.close();
            choseFile = true;
        });
        chooseTrackMenu(surface, position, menuText);
        QTRY_VERIFY(choseFile);
    }
}

void ApplicationGuiTests::reopeningContextMenuKeepsEachCommandWithItsTarget() {
    TestSupport::TrackEditorWindow editor;
    TestSupport::showQuickEditorWindow(editor, {880, 480});
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas && canvas->isVisible());
    const auto position = canvas->mapToGlobal(QPointF(24, 24));
    QStringList edited;
    const auto createMenu = [&](const QString &target) {
        auto menu = std::make_unique<QuickMenu>();
        const auto add = [&](QuickMenu *parent, const QString &label) {
            connect(parent->addAction(label), &QAction::triggered, &editor,
                    [&, target] { edited.append(target); });
        };
        add(menu.get(), QStringLiteral("Edit"));
        add(menu->addMenu(QStringLiteral("More")), target);
        return menu;
    };
    auto first = createMenu(QStringLiteral("First"));
    const QPointer<QuickMenu> retired(first.get());
    EditorContextMenuPresenter::popup(std::move(first), canvas, position);
    QTRY_VERIFY(TestSupport::editorContextMenu());
    auto *edit = TestSupport::editorContextAction(*TestSupport::editorContextMenu(), "Edit");
    QVERIFY(edit && edit->isEnabled());

    // Open the next target before the previous activation returns to the event loop.
    QVERIFY(QMetaObject::invokeMethod(edit, "click"));
    auto second = createMenu(QStringLiteral("Second"));
    second->actions().first()->setEnabled(false);
    second->addSeparator();
    second->addAction(QStringLiteral("Extra"));
    EditorContextMenuPresenter::popup(std::move(second), canvas, position + QPointF(32, 8));
    QTRY_COMPARE(edited, QStringList{"First"});
    QTRY_VERIFY(!retired);
    QTRY_VERIFY(TestSupport::editorContextMenu());
    auto *content = TestSupport::editorContextMenu();
    edit = TestSupport::editorContextAction(*content, "Edit");
    QVERIFY(edit && !edit->isEnabled());
    QVERIFY(TestSupport::editorContextAction(*content, "Extra"));
    auto *more = TestSupport::editorContextAction(*content, "More");
    QVERIFY(more);
    const QPointer<QObject> submenu = more->property("subMenu").value<QObject *>();
    TestSupport::clickEditorContextAction(more);
    QTRY_VERIFY(TestSupport::openedPopupWindow(submenu));
    auto *choices = submenu->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    TestSupport::clickEditorContextAction(TestSupport::editorContextAction(*choices, "Second"));
    QTRY_COMPARE(edited, (QStringList{"First", "Second"}));
    QTRY_VERIFY(!TestSupport::editorContextMenu());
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
    auto *canvas = editor.editor().canvas();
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
    chooseTrackMenu(canvas, clipPosition,
                    EditorInteraction::commandText(EditorInteraction::Command::Cut));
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
    auto *canvas = editor.editor().canvas();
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
        QTRY_VERIFY(backendReplaced);
        QPointer<MessageDialog> failure;
        const auto findFailure = []() -> MessageDialog * {
            for (auto *window : QGuiApplication::topLevelWindows()) {
                auto *dialog = qobject_cast<MessageDialog *>(window);
                if (dialog && dialog->isVisible() && dialog->title() == TrackController::tr("Error"))
                    return dialog;
            }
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
        QVERIFY(TestSupport::clickDialogButton(*failure, TrackController::tr("Close")));
        QTRY_VERIFY(failure.isNull());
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
    auto *canvas = editor.editor().canvas();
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

void ApplicationGuiTests::clipContextMenuMuteActionsFollowSelection() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });

    Automation::TrackDraftDto firstTrackDraft;
    firstTrackDraft.name = QStringLiteral("First track");
    firstTrackDraft.clips = {
        singingClipDraft(QStringLiteral("A"), 0, 960),
        singingClipDraft(QStringLiteral("B"), 1200, 960),
        singingClipDraft(QStringLiteral("C"), 2400, 960),
    };
    Automation::TrackDraftDto secondTrackDraft;
    secondTrackDraft.name = QStringLiteral("Second track");
    secondTrackDraft.clips = {singingClipDraft(QStringLiteral("D"), 0, 960)};
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstTrackDraft));
    QVERIFY(runtime.project().insertTrack(commandContext(), 1, secondTrackDraft));
    QCOMPARE(context->m_appModel->tracks().size(), 2);

    const auto clipNamed = [&](const QString &name) -> Clip * {
        for (auto *track : context->m_appModel->tracks()) {
            for (auto *clip : track->clips()) {
                if (clip->name() == name)
                    return clip;
            }
        }
        return nullptr;
    };
    auto *clipA = clipNamed(QStringLiteral("A"));
    auto *clipB = clipNamed(QStringLiteral("B"));
    auto *clipC = clipNamed(QStringLiteral("C"));
    auto *clipD = clipNamed(QStringLiteral("D"));
    QVERIFY(clipA && clipB && clipC && clipD);
    const auto idA = clipA->id();
    const auto idB = clipB->id();
    const auto idC = clipC->id();
    const auto idD = clipD->id();

    auto *canvas = editor.editor().canvas();
    showTrackEditor(editor, canvas);
    if (QTest::currentTestFailed())
        return;
    for (const auto id : {idA, idB, idC, idD})
        QTRY_VERIFY(TestSupport::trackClip(editor, id).has_value());
    QPoint posA, posB, posC, posD;
    const auto locate = [&](int id, QPoint &point) {
        const auto candidate = clipMenuPoint(editor, canvas, id);
        if (!candidate || !canvas->boundingRect().toRect().contains(*candidate))
            return false;
        point = *candidate;
        return true;
    };
    QVERIFY(locate(idA, posA));
    QVERIFY(locate(idB, posB));
    QVERIFY(locate(idC, posC));
    QVERIFY(locate(idD, posD));

    const auto checkStates = [&](QQuickItem &menu, bool muteEnabled, bool unmuteEnabled,
                                 bool propertiesEnabled) {
        auto *mute =
            TestSupport::editorContextAction(menu, TrackEditorContextMenuController::tr("Mute"));
        auto *unmute =
            TestSupport::editorContextAction(menu, TrackEditorContextMenuController::tr("Unmute"));
        auto *properties = TestSupport::editorContextAction(
            menu, TrackEditorContextMenuController::tr("Properties..."));
        QVERIFY(mute && unmute && properties);
        for (auto *row : {mute, unmute, properties}) {
            auto *action = qobject_cast<QAction *>(
                row->property("modelAction").value<QObject *>());
            QVERIFY(action);
            QVERIFY(!action->icon().isNull());
        }
        QCOMPARE(mute->isEnabled(), muteEnabled);
        QCOMPARE(unmute->isEnabled(), unmuteEnabled);
        QCOMPARE(properties->isEnabled(), propertiesEnabled);
    };
    const auto tr = [](const char *text) {
        return TrackEditorContextMenuController::tr(text);
    };
    const auto expectedRows = QStringList{
        EditorInteraction::commandText(EditorInteraction::Command::Cut),
        EditorInteraction::commandText(EditorInteraction::Command::Copy),
        EditorInteraction::commandText(EditorInteraction::Command::DeleteSelection),
        tr("Split"),
        QStringLiteral("<separator>"), tr("Mute"), tr("Unmute"),
        QStringLiteral("<separator>"), tr("Properties..."),
    };
    const auto checkCommandShortcut = [&](QQuickItem &menu,
                                          const EditorInteraction::Command command) {
        auto *row = TestSupport::editorContextAction(menu,
                                                      EditorInteraction::commandText(command));
        QVERIFY(row);
        auto *action = qvariant_cast<QAction *>(row->property("modelAction"));
        QVERIFY(action);
        QVERIFY(!action->icon().isNull());
        QCOMPARE(action->shortcut(), EditorInteraction::commandShortcuts(command).first());
    };

    historyManager->reset();
    const auto beforeMute = runtime.documentVersion();
    editorViewController->setActiveRegion(EditorViewGlobal::Region::PianoRoll);
    QCOMPARE(editorViewController->activeEditTarget(), EditorInteraction::Target::PianoRoll);
    withTrackMenu(canvas, posA, [&](QQuickItem &menu) {
        QCOMPARE(editorViewController->activeEditTarget(), EditorInteraction::Target::Tracks);
        checkStates(menu, true, false, true);
        QCOMPARE(menuRowTexts(menu), expectedRows);
        using EditorInteraction::Command;
        checkCommandShortcut(menu, Command::Cut);
        checkCommandShortcut(menu, Command::Copy);
        checkCommandShortcut(menu, Command::DeleteSelection);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Mute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(clipA->mute());
    QVERIFY(!clipB->mute() && !clipC->mute() && !clipD->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeMute.revision + 1);
    historyManager->undo();
    QVERIFY(!clipA->mute());
    QVERIFY(!historyManager->canUndo());

    withTrackMenu(canvas, posA, [&](QQuickItem &menu) {
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Mute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(clipA->mute());
    historyManager->reset();
    const auto beforeUnmute = runtime.documentVersion();
    withTrackMenu(canvas, posA, [&](QQuickItem &menu) {
        checkStates(menu, false, true, true);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Unmute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!clipA->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeUnmute.revision + 1);
    historyManager->undo();
    QVERIFY(clipA->mute());
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idA), false));
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idB), false));
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idC), false));
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idD), false));
    QVERIFY(!clipA->mute() && !clipB->mute() && !clipC->mute() && !clipD->mute());

    trackController->selectClipsAndTrack({idA, idB, idC});
    QCOMPARE(appStatus->selectedClips.get().size(), 3);
    historyManager->reset();
    const auto beforeBatch = runtime.documentVersion();
    withTrackMenu(canvas, posB, [&](QQuickItem &menu) {
        checkStates(menu, true, false, false);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Mute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(clipA->mute() && clipB->mute() && clipC->mute());
    QVERIFY(!clipD->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeBatch.revision + 1);
    QCOMPARE(appStatus->selectedClips.get().size(), 3);
    withTrackMenu(canvas, posB, [&](QQuickItem &menu) {
        checkStates(menu, false, true, false);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Unmute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!clipA->mute() && !clipB->mute() && !clipC->mute());
    QVERIFY(!clipD->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeBatch.revision + 2);
    historyManager->undo();
    QVERIFY(clipA->mute() && clipB->mute() && clipC->mute());
    historyManager->undo();
    QVERIFY(!clipA->mute() && !clipB->mute() && !clipC->mute());
    QVERIFY(!historyManager->canUndo());

    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idA), true));
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idB), false));
    QVERIFY(runtime.project().setClipMute(commandContext(), Automation::ClipId(idC), false));
    QVERIFY(clipA->mute() && !clipB->mute() && !clipC->mute());
    historyManager->reset();
    trackController->selectClipsAndTrack({idA, idB, idC});
    const auto beforeMixed = runtime.documentVersion();
    withTrackMenu(canvas, posB, [&](QQuickItem &menu) {
        checkStates(menu, true, true, false);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Mute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(clipA->mute() && clipB->mute() && clipC->mute());
    QVERIFY(!clipD->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeMixed.revision + 1);
    historyManager->undo();
    QVERIFY(clipA->mute() && !clipB->mute() && !clipC->mute());
    trackController->selectClipsAndTrack({idA, idB, idC});
    withTrackMenu(canvas, posB, [&](QQuickItem &menu) {
        checkStates(menu, true, true, false);
        TestSupport::clickEditorContextAction(
            TestSupport::editorContextAction(menu, tr("Unmute")));
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!clipA->mute() && !clipB->mute() && !clipC->mute());
    QVERIFY(!clipD->mute());
    historyManager->undo();
    QVERIFY(clipA->mute() && !clipB->mute() && !clipC->mute());
}

void ApplicationGuiTests::clipPropertiesDialogEditsGainAndMute_data() {
    QTest::addColumn<bool>("audio");
    QTest::newRow("singing-clip") << false;
    QTest::newRow("audio-clip") << true;
}

void ApplicationGuiTests::clipPropertiesDialogEditsGainAndMute() {
    QFETCH(bool, audio);
    QString audioPath;
    std::unique_ptr<QTemporaryDir> ownedDirectory;
    if (audio) {
        ownedDirectory = std::make_unique<QTemporaryDir>(
            dataRoot.filePath(QStringLiteral("clip-properties-XXXXXX")));
        QVERIFY(ownedDirectory->isValid());
        ownedDirectory->setAutoRemove(false);
        audioPath = ownedDirectory->filePath(QStringLiteral("gain.wav"));
        const auto error = createWaveFixture(audioPath);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    TestSupport::TrackEditorWindow editor;
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });

    Automation::ClipDraftDto clipDraft;
    clipDraft.type = audio ? Automation::ClipDraftDto::Type::Audio
                           : Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name =
        audio ? QStringLiteral("Audio clip") : QStringLiteral("Singing clip");
    clipDraft.properties.start = 960;
    clipDraft.properties.length = audio ? 480 : 1920;
    clipDraft.properties.clipLen = clipDraft.properties.length;
    clipDraft.properties.gain = -3.0;
    clipDraft.properties.mute = false;
    if (audio)
        clipDraft.audioPath = audioPath;
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Clip track");
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));
    auto *track = context->m_appModel->tracks().first();
    auto *clip = *track->clips().begin();
    QVERIFY(clip);
    const auto clipId = clip->id();
    if (audio) {
        auto *audioClip = qobject_cast<AudioClip *>(clip);
        QVERIFY(audioClip);
        QTRY_COMPARE_WITH_TIMEOUT(audioClip->audioInfo().frames, 800, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    }

    auto *canvas = editor.editor().canvas();
    showTrackEditor(editor, canvas);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(TestSupport::trackClip(editor, clipId).has_value());
    const auto pointOption = clipMenuPoint(editor, canvas, clipId);
    QVERIFY(pointOption);
    const auto point = *pointOption;
    QVERIFY(canvas->boundingRect().toRect().contains(point));

    withTrackMenu(canvas, point, [&](QQuickItem &menu) {
        auto *mute =
            TestSupport::editorContextAction(menu, TrackEditorContextMenuController::tr("Mute"));
        auto *unmute =
            TestSupport::editorContextAction(menu, TrackEditorContextMenuController::tr("Unmute"));
        auto *properties = TestSupport::editorContextAction(
            menu, TrackEditorContextMenuController::tr("Properties..."));
        QVERIFY(mute && unmute && properties);
        QVERIFY(mute->isEnabled());
        QVERIFY(!unmute->isEnabled());
        QVERIFY(properties->isEnabled());
        const auto rows = menuRowTexts(menu);
        QVERIFY(rows.size() >= 5);
        QCOMPARE(rows.mid(rows.size() - 5),
                 (QStringList{QStringLiteral("<separator>"),
                              TrackEditorContextMenuController::tr("Mute"),
                              TrackEditorContextMenuController::tr("Unmute"),
                              QStringLiteral("<separator>"),
                              TrackEditorContextMenuController::tr("Properties...")}));
    });
    if (QTest::currentTestFailed())
        return;

    historyManager->reset();
    const auto before = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        QCOMPARE(dialog.title(), ClipPropertiesDialog::tr("Clip Properties"));
        QCOMPARE(dialog.description(), clip->name());
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        auto *muteCheck = namedItem(*form, "clipMuteCheckBox");
        auto *resetButton = namedItem(*form, "btnResetClipGain");
        QVERIFY(gainField && muteCheck && resetButton);
        QCOMPARE(dialog.gain(), -3.0);
        QCOMPARE(dialog.muted(), false);
        QTRY_COMPARE(gainField->property("text").toString(), VolumeUtils::gainText(-3.0));
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier,
                          TestSupport::quickCenter(muteCheck));
        QTRY_VERIFY(dialog.muted());
        editClipGain(dialog, gainField, QLocale().toString(-6.0, 'f', 1), Qt::Key_Return);
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(clip->gain(), -6.0);
    QVERIFY(clip->mute());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(clip->gain(), -3.0);
    QVERIFY(!clip->mute());
    QVERIFY(!historyManager->canUndo());

    const auto beforeCancel = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        auto *muteCheck = namedItem(*form, "clipMuteCheckBox");
        QVERIFY(gainField && muteCheck);
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier,
                          TestSupport::quickCenter(muteCheck));
        QTRY_VERIFY(dialog.muted());
        gainField->forceActiveFocus();
        QTRY_VERIFY(gainField->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_Up);
        QTRY_COMPARE(dialog.gain(), -2.0);
        QCOMPARE(gainField->property("text").toString(), VolumeUtils::gainText(-2.0));
        const QPointer<ClipPropertiesDialog> alive(&dialog);
        QTest::keyClick(&dialog, Qt::Key_Escape);
        QTRY_VERIFY(!alive || !alive->isVisible());
    });
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(clip->gain(), -3.0);
    QVERIFY(!clip->mute());
    QCOMPARE(runtime.documentVersion(), beforeCancel);
    QVERIFY(!historyManager->canUndo());

    historyManager->reset();
    const auto beforeInfinite = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        QVERIFY(gainField);
        editClipGain(dialog, gainField, QStringLiteral("invalid"), Qt::Key_Return);
        QVERIFY(dialog.isVisible());
        QCOMPARE(dialog.gain(), -3.0);
        QCOMPARE(gainField->property("text").toString(), QStringLiteral("invalid"));
        QCOMPARE(runtime.documentVersion(), beforeInfinite);
        const QPointer<ClipPropertiesDialog> alive(&dialog);
        editClipGain(dialog, gainField, QStringLiteral("-∞"), Qt::Key_Return);
        QTRY_VERIFY(!alive || !alive->isVisible());
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(clip->gain(), VolumeUtils::minGain);
    QVERIFY(!clip->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeInfinite.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(clip->gain(), -3.0);

    historyManager->reset();
    const auto beforeReset = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        auto *resetButton = namedItem(*form, "btnResetClipGain");
        QVERIFY(gainField && resetButton);
        QCOMPARE(dialog.gain(), -3.0);
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier,
                          TestSupport::quickCenter(resetButton));
        QTRY_COMPARE(dialog.gain(), 0.0);
        QTRY_COMPARE(gainField->property("text").toString(), VolumeUtils::gainText(0.0));
        gainField->forceActiveFocus();
        QTRY_VERIFY(gainField->hasActiveFocus());
        const QPointer<ClipPropertiesDialog> alive(&dialog);
        QTest::keyClick(&dialog, Qt::Key_Return);
        QTRY_VERIFY(!alive || !alive->isVisible());
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(clip->gain(), 0.0);
    QVERIFY(!clip->mute());
    QCOMPARE(runtime.documentVersion().revision, beforeReset.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(clip->gain(), -3.0);

    historyManager->reset();
    const auto beforeClamp = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        QVERIFY(gainField);
        editClipGain(dialog, gainField, QLocale().toString(100.0, 'f', 1), Qt::Key_Return);
    });
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(clip->gain(), VolumeUtils::maxGain);
    QCOMPARE(runtime.documentVersion().revision, beforeClamp.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(clip->gain(), -3.0);

    historyManager->reset();
    const auto unchanged = runtime.documentVersion();
    withClipPropertiesDialog(editor, canvas, point, [&](ClipPropertiesDialog &dialog) {
        auto *form = dialog.formItem();
        QVERIFY(form);
        auto *gainField = namedItem(*form, "clipGainField");
        QVERIFY(gainField);
        gainField->forceActiveFocus();
        QTRY_VERIFY(gainField->hasActiveFocus());
        const QPointer<ClipPropertiesDialog> alive(&dialog);
        QTest::keyClick(&dialog, Qt::Key_Return);
        QTRY_VERIFY(!alive || !alive->isVisible());
    });
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(clip->gain(), -3.0);
    QVERIFY(!clip->mute());
    QCOMPARE(runtime.documentVersion(), unchanged);
    QVERIFY(!historyManager->canUndo());
}
