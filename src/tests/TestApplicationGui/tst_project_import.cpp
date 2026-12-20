#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GeneralOption.h"
#include "Modules/ProjectConverters/DspxConfigPage.h"
#include "Modules/ProjectConverters/MidiConfigPage.h"
#include "Modules/ProjectConverters/MidiBatchImportDialog.h"
#include "Modules/ProjectFormats/ProjectImportConfigDialog.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "../TestSupport/MainMenuControls.h"
#include "UI/Window/MainWindow.h"

#include <lite/History/HistoryManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectConverters/MidiConverter.h>
#include <lite/ProjectConverters/MidiTextCodecConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QMimeData>
#include <QPointer>
#include <QScopeGuard>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>

namespace {
    void createImportFile(const QString &path, const bool midi, double tempo = 87.0) {
        AppModel source;
        source.setTimeline(Timeline(
            {
                {0, tempo}
        },
            {{0, 6, 8}}));
        for (int index = 0; index < 2; ++index) {
            auto *track = new Track;
            track->setName(index == 0 ? QStringLiteral("Not selected")
                                      : QStringLiteral("Imported lead"));
            auto *clip = new SingingClip;
            clip->setName(track->name());
            clip->setStart(0);
            clip->setClipStart(0);
            clip->setLength(1920);
            clip->setClipLen(1920);
            auto *note = new Note(clip);
            note->setLocalStart(240);
            note->setLength(480);
            note->setKeyIndex(index == 0 ? 60 : 64);
            note->setLyric(index == 0 ? QStringLiteral("discard") : QStringLiteral("你好"));
            clip->insertNote(note);
            track->insertClip(clip);
            QVERIFY(source.appendTrack(track));
        }
        QString error;
        if (midi) {
            MidiConverter converter;
            QVERIFY2(converter.save(path, &source, error), qPrintable(error));
        } else {
            DspxProjectConverter converter;
            QVERIFY2(converter.save(path, &source, error), qPrintable(error));
        }
    }

    QQuickItem *importControl(const ProjectImportConfigDialog &dialog, const char *name) {
        return TestSupport::findQuickItem(dialog.formItem(), [name](const QQuickItem *item) {
            return item->objectName() == QLatin1StringView(name);
        });
    }

    void clickImportControl(ProjectImportConfigDialog &dialog, QQuickItem *item) {
        QVERIFY(item && item->isVisible() && item->isEnabled());
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier, TestSupport::quickCenter(item));
    }

    template <typename Page>
    void selectImportContent(ProjectImportConfigDialog &dialog, Page *page,
                             const bool importSignature = true) {
        auto *tracks = importControl(dialog, "projectImportTracks");
        auto *all = importControl(dialog, "projectImportSelectAll");
        auto *tempo = importControl(dialog, "projectImportTempo");
        auto *signature = importControl(dialog, "projectImportTimeSignature");
        QVERIFY(page && tracks && all && tempo && signature);
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Checked));
        clickImportControl(dialog, all);
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Unchecked));
        QVERIFY(page->selectedTracks().isEmpty());

        tracks->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(tracks->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_I);
        QQuickItem *selected = nullptr;
        QTRY_VERIFY(selected = TestSupport::findQuickItem(tracks, [](const QQuickItem *item) {
            return item->property("trackName").toString() == QStringLiteral("Imported lead");
        }));
        const auto trackIndex = selected->property("index").toInt();
        QCOMPARE(tracks->property("currentIndex").toInt(), trackIndex);
        clickImportControl(dialog, selected);
        QTRY_VERIFY(tracks->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_Space);
        QCOMPARE(page->selectedTracks(), QList<int>{trackIndex});
        QCOMPARE(all->property("checkState").toInt(), int(Qt::PartiallyChecked));
        QVERIFY(tempo->property("checked").toBool());
        QVERIFY(signature->property("checked").toBool());
        clickImportControl(dialog, tempo);
        QVERIFY(!tempo->property("checked").toBool());
        if (!importSignature) {
            clickImportControl(dialog, signature);
            QVERIFY(!signature->property("checked").toBool());
        }
        const auto input = page->collectInput();
        QCOMPARE(input.tracks.selectedTrackIndices, QList<int>{trackIndex});
        QVERIFY(!input.timeline.importTempo);
        QCOMPARE(input.timeline.importTimeSignature, importSignature);
    }

    void selectMidiCodec(ProjectImportConfigDialog &dialog,
                         const QByteArray &codec = QByteArrayLiteral("UTF-8")) {
        auto *encoding = importControl(dialog, "projectImportEncoding");
        QVERIFY(encoding);
        int selectedIndex = -1;
        const auto codecs = MidiTextCodecConverter::availableCodecs();
        for (int index = 0; index < codecs.size(); ++index) {
            if (codecs.at(index).identifier.compare(codec, Qt::CaseInsensitive) == 0) {
                selectedIndex = index;
                break;
            }
        }
        QVERIFY(selectedIndex >= 0);
        encoding->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(encoding->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_Home);
        for (int index = 0; index < selectedIndex; ++index)
            QTest::keyClick(&dialog, Qt::Key_Down);
        QCOMPARE(encoding->property("currentIndex").toInt(), selectedIndex);
    }

    void selectMidiEncoding(ProjectImportConfigDialog &dialog, MidiConfigPage *page) {
        auto *preview = importControl(dialog, "projectImportLyricsPreview");
        QVERIFY(preview);
        const auto selection = page->selectedTracks();
        selectMidiCodec(dialog, QByteArrayLiteral("ISO-8859-1"));
        if (QTest::currentTestFailed())
            return;
        QVERIFY(preview->property("text").toString().trimmed() != QStringLiteral("你好"));
        QCOMPARE(page->selectedTracks(), selection);
        selectMidiCodec(dialog);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(page->selectedCodec().toUpper(), QByteArrayLiteral("UTF-8"));
        QVERIFY(preview->property("readOnly").toBool());
        QCOMPARE(preview->property("text").toString().trimmed(), QStringLiteral("你好"));
    }

    void chooseCurrentMidiCodecFromPopup(ProjectImportConfigDialog &dialog) {
        auto *encoding = importControl(dialog, "projectImportEncoding");
        QVERIFY(encoding);
        auto *popup = encoding->property("popup").value<QObject *>();
        QVERIFY(popup);
        clickImportControl(dialog, encoding);
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *list = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(list);
        QTRY_VERIFY(list->window() == &dialog || TestSupport::openedPopupWindow(popup));
        const int index = encoding->property("currentIndex").toInt();
        QQuickItem *option = nullptr;
        QTRY_VERIFY((QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(option), index) &&
                     option && list->contains(list->mapFromItem(option, option->boundingRect().center()))));
        if (option->window() == &dialog)
            clickImportControl(dialog, option);
        else
            TestSupport::clickPopupControl(option);
        QTRY_VERIFY(!popup->property("opened").toBool());
    }
}

void ApplicationGuiTests::interactiveProjectImportRespectsSelectionAndCancellation_data() {
    QTest::addColumn<bool>("midi");
    QTest::addColumn<bool>("externalConversion");
    QTest::newRow("midi") << true << false;
    QTest::newRow("dspx") << false << false;
    QTest::newRow("libresvip") << false << true;
}

void ApplicationGuiTests::interactiveProjectImportRespectsSelectionAndCancellation() {
    QFETCH(bool, midi);
    QFETCH(bool, externalConversion);
    const auto previousConverter = appOptions->general()->libreSVIPPath;
    const auto previousResult = qgetenv("DSEL_TEST_LIBRESVIP_RESULT");
    const bool resultWasSet = qEnvironmentVariableIsSet("DSEL_TEST_LIBRESVIP_RESULT");
    const auto restoreConverter = qScopeGuard([&] {
        if (!externalConversion)
            return;
        appOptions->general()->libreSVIPPath = previousConverter;
        if (resultWasSet)
            qputenv("DSEL_TEST_LIBRESVIP_RESULT", previousResult);
        else
            qunsetenv("DSEL_TEST_LIBRESVIP_RESULT");
    });
    if (externalConversion) {
        const auto executable = QString::fromUtf8(LITE_TEST_CONVERTER_FIXTURE);
        QVERIFY2(QFileInfo(executable).isFile(), qPrintable(executable));
        appOptions->general()->libreSVIPPath = executable;
        qputenv("DSEL_TEST_LIBRESVIP_RESULT", "success");
    }
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(midi                 ? QStringLiteral("selection.mid")
                                         : externalConversion ? QStringLiteral("selection.svp")
                                                              : QStringLiteral("selection.dspx"));
    createImportFile(path, midi);
    if (QTest::currentTestFailed())
        return;

    auto &runtime = *context->m_coreRuntime;
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    auto window = std::make_unique<MainWindow>();
    const auto clearWindow = qScopeGuard([] {
        documentWorkflowController->setUi(nullptr);
        trackController->setPresentationWindow(nullptr);
    });
    window->resize(1200, 800);
    window->show();
    window->requestActivate();
    QTRY_VERIFY(window->isActive());
    auto *menuBar = window->menuView();
    QVERIFY(menuBar);
    menuBar->setNativeMenuBar(false);
    auto *titleBar = window->titleBar();
    QVERIFY(titleBar);
    titleBar->setInWindowMenu(true);
    QuickMenu *fileMenu = nullptr;
    QuickMenu *importMenu = nullptr;
    for (auto *entry : menuBar->topLevelMenuActions()) {
        for (auto *action : QuickMenu::fromAction(entry)->actions()) {
            if (auto *submenu = QuickMenu::fromAction(action); submenu &&
                action->text() == QCoreApplication::translate("MainMenuViewPrivate", "Import")) {
                fileMenu = QuickMenu::fromAction(entry);
                importMenu = submenu;
            }
        }
    }
    QVERIFY(fileMenu && importMenu);
    QAction *importAction = nullptr;
    const auto label = QCoreApplication::translate(
        "MainMenuViewPrivate", midi                 ? "MIDI file..."
                               : externalConversion ? "Project file (LibreSVIP)..."
                                                    : "DiffScope project file...");
    for (auto *action : importMenu->actions()) {
        if (action->text() == label)
            importAction = action;
    }
    QVERIFY(importAction);
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*appModel);
    const auto originalTimeline = appModel->timeline();
    const auto originalLoop = appStatus->loopSettings.get();
    const auto originalTracks = appModel->tracks();
    const auto originalProjectPath = documentWorkflowController->projectPath();
    historyManager->reset();
    const auto cancelPending = qScopeGuard([] {
        if (documentWorkflowController->busy())
            documentWorkflowController->cancelCurrentOperation();
    });

    const auto importWithConfirmation = [&](const bool accept) {
        bool configured = false;
        bool fileChosen = false;
        TestSupport::FilePickerResponse fileResponse([&](QQuickWindow &picker) {
            QVERIFY(!fileChosen);
            fileChosen = true;
            TestSupport::enterFilePath(picker, path);
        });
        TestSupport::ModalDialogResponse<ProjectImportConfigDialog> response([&](ProjectImportConfigDialog &dialog) {
            QVERIFY(dialog.formItem() && QTest::qWaitForWindowExposed(&dialog));
            QCOMPARE(dialog.transientParent(), window.get());
            QCOMPARE(dialog.modality(), Qt::WindowModal);
            if (midi) {
                auto *page = qobject_cast<MidiConfigPage *>(dialog.page());
                selectImportContent(dialog, page, false);
                if (QTest::currentTestFailed())
                    return;
                selectMidiEncoding(dialog, page);
            } else {
                selectImportContent(dialog, qobject_cast<DspxConfigPage *>(dialog.page()));
            }
            if (QTest::currentTestFailed())
                return;
            configured = true;
            if (accept)
                QVERIFY(TestSupport::clickDialogButton(dialog, ProjectImportConfigDialog::tr("OK")));
            else
                QTest::keyClick(&dialog, Qt::Key_Escape);
        });
        QVERIFY(importAction->isEnabled());
        if (midi && accept) {
            TestSupport::openMainMenu(*menuBar, *fileMenu);
            if (QTest::currentTestFailed())
                return;
            TestSupport::clickMenuRow(*menuBar, *fileMenu, *importMenu->menuAction());
            if (QTest::currentTestFailed())
                return;
            TestSupport::clickMenuRow(*menuBar, *importMenu, *importAction);
        } else {
            importAction->trigger();
        }
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(configured && !documentWorkflowController->busy());
        QVERIFY(fileChosen);
    };

    importWithConfirmation(false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(appModel->tracks(), originalTracks);
    QCOMPARE(appModel->timeline(), originalTimeline);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeModel);
    QCOMPARE(appStatus->loopSettings.get(), originalLoop);
    QVERIFY(!historyManager->canUndo());

    importWithConfirmation(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(appModel->tracks().size(), originalTracks.size() + 1);
    for (qsizetype index = 0; index < originalTracks.size(); ++index)
        QCOMPARE(appModel->tracks().at(index), originalTracks.at(index));
    const auto *track = appModel->tracks().last();
    QCOMPARE(track->name(), QStringLiteral("Imported lead"));
    QCOMPARE(track->clips().count(), 1);
    const auto *clip = dynamic_cast<const SingingClip *>(*track->clips().begin());
    QVERIFY(clip);
    QCOMPARE(clip->notes().count(), 1);
    const auto *note = *clip->notes().begin();
    QCOMPARE(note->lyric(), QStringLiteral("你好"));
    QCOMPARE(note->globalStart(), 240);
    QCOMPARE(note->length(), 480);
    QCOMPARE(note->keyIndex(), 64);
    QCOMPARE(appModel->timeline().tempos(), originalTimeline.tempos());
    const auto expectedSignatures = midi ? originalTimeline.timeSignatures()
                                         : QList<TimeSignature>{
                                               {0, 6, 8}
    };
    QCOMPARE(appModel->timeline().timeSignatures(), expectedSignatures);
    QCOMPARE(appStatus->loopSettings.get(), originalLoop);
    QCOMPARE(documentWorkflowController->projectPath(), originalProjectPath);
    QCOMPARE(runtime.documentVersion().documentId, before.documentId);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
    const auto importedModel = TestSupport::projectSnapshot(*appModel);

    historyManager->undo();
    QCOMPARE(appModel->tracks(), originalTracks);
    QCOMPARE(appModel->timeline(), originalTimeline);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(appModel->tracks().size(), originalTracks.size() + 1);
    QCOMPARE(appModel->tracks().last()->name(), QStringLiteral("Imported lead"));
    QCOMPARE(appModel->timeline().timeSignatures(), expectedSignatures);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), importedModel);

    if (midi) {
        const auto importedVersion = runtime.documentVersion();
        for (const bool destroyOwner : {false, true}) {
            documentWorkflowController->requestImport(path);
            QPointer<ProjectImportConfigDialog> dialog;
            QTRY_VERIFY((dialog = TestSupport::visibleDialogForWindow<ProjectImportConfigDialog>(
                             *window)));
            QVERIFY(QTest::qWaitForWindowExposed(dialog.data()));
            if (destroyOwner)
                window.reset();
            else
                documentWorkflowController->cancelCurrentOperation();
            QTRY_VERIFY(!documentWorkflowController->busy());
            QTRY_VERIFY(dialog.isNull());
            QCOMPARE(runtime.documentVersion(), importedVersion);
            QCOMPARE(TestSupport::projectSnapshot(*appModel), importedModel);
        }
    }
}

void ApplicationGuiTests::midiChannelSelectionRebuildsTracksBeforeImport_data() {
    QTest::addColumn<bool>("separate");
    QTest::newRow("merged-channels") << false;
    QTest::newRow("separate-channels") << true;
}

void ApplicationGuiTests::midiChannelSelectionRebuildsTracksBeforeImport() {
    QFETCH(bool, separate);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("layered.mid"));
    // One SMF track contains simultaneous notes on two MIDI channels.
    const auto bytes = QByteArray::fromHex("4d546864000000060000000101e04d54726b00000015"
                                           "00903c40009140408360803c400081404000ff2f00");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto originalTracks = appModel->tracks();
    historyManager->reset();
    const auto cancelPending = qScopeGuard([&] {
        if (documentWorkflowController->busy())
            documentWorkflowController->cancelCurrentOperation();
    });
    documentWorkflowController->requestImport(path);
    ProjectImportConfigDialog *dialog = nullptr;
    QTRY_VERIFY(
        (dialog = qobject_cast<ProjectImportConfigDialog *>(QGuiApplication::modalWindow())));
    auto *page = qobject_cast<MidiConfigPage *>(dialog->page());
    QVERIFY(page && dialog->formItem() && QTest::qWaitForWindowExposed(dialog));
    const QByteArray codec = "ISO-8859-1";
    selectMidiCodec(*dialog, codec);
    if (QTest::currentTestFailed())
        return;
    auto *encoding = importControl(*dialog, "projectImportEncoding");
    QVERIFY(encoding);
    const auto visibleCodec = encoding->property("currentIndex").toInt();
    auto *channels = importControl(*dialog, "projectImportSeparateChannels");
    QVERIFY(channels && channels->property("checked").toBool());
    QCOMPARE(page->selectedTracks().size(), 2);
    clickImportControl(*dialog, channels);
    QVERIFY(!channels->property("checked").toBool());
    QTRY_COMPARE(page->selectedTracks().size(), 1);
    if (separate) {
        clickImportControl(*dialog, channels);
        QVERIFY(channels->property("checked").toBool());
        QTRY_COMPARE(page->selectedTracks().size(), 2);
    }
    QCOMPARE(page->separateMidiChannels(), separate);
    QCOMPARE(page->selectedCodec().toUpper(), codec);
    QCOMPARE(encoding->property("currentIndex").toInt(), visibleCodec);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(appModel->tracks(), originalTracks);
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(dialog, Qt::Key_Return);
    QTRY_VERIFY(!documentWorkflowController->busy());
    QCOMPARE(appModel->tracks().size(), originalTracks.size() + (separate ? 2 : 1));
    QList<int> pitches;
    for (qsizetype index = originalTracks.size(); index < appModel->tracks().size(); ++index) {
        const auto *track = appModel->tracks()[index];
        QCOMPARE(track->clips().count(), 1);
        const auto *clip = dynamic_cast<const SingingClip *>(*track->clips().begin());
        QVERIFY(clip);
        QCOMPARE(clip->notes().count(), separate ? 1 : 2);
        for (const auto *note : clip->notes()) {
            QCOMPARE(note->globalStart(), 0);
            QCOMPARE(note->length(), 480);
            pitches.append(note->keyIndex());
        }
    }
    std::sort(pitches.begin(), pitches.end());
    QCOMPARE(pitches, QList<int>({60, 64}));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    historyManager->undo();
    QCOMPARE(appModel->tracks(), originalTracks);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::droppingAudioFilesCommitsOneBatchToTheSelectedTracks_data() {
    QTest::addColumn<bool>("appendTracks");
    QTest::addColumn<bool>("belowContent");
    QTest::newRow("existing-track-and-overflow") << false << false;
    QTest::newRow("append-after-existing-track") << true << false;
    // The empty area below the append row belongs to it: dropping there must not be a no-op.
    QTest::newRow("below-the-append-slot") << true << true;
}

void ApplicationGuiTests::droppingAudioFilesCommitsOneBatchToTheSelectedTracks() {
    QFETCH(bool, appendTracks);
    QFETCH(bool, belowContent);
    QTemporaryDir directory(dataRoot.filePath(QStringLiteral("audio-drop-XXXXXX")));
    QVERIFY(directory.isValid());
    // The application fixture releases cached source handles before removing its data root.
    directory.setAutoRemove(false);
    const QStringList paths{directory.filePath(QStringLiteral("first.wav")),
                            directory.filePath(QStringLiteral("second.wav"))};
    for (const auto &path : paths) {
        const auto error = createWaveFixture(path);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto releaseAudio = qScopeGuard([&] {
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QTest::qVerify(bool(reset), "document reset", "release imported audio", __FILE__, __LINE__);
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release temporary audio files", __FILE__,
                       __LINE__);
    });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto previousDialogParent = WindowDialogs::defaultOwner();
    WindowDialogs::setDefaultOwner(&editor);
    const auto clearDialogParent = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        WindowDialogs::setDefaultOwner(previousDialogParent);
    });
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Drop destination");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *existingTrack = appModel->tracks().first();
    const auto existingId = existingTrack->id();
    editor.resize(1200, 500);

    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isVisible() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(*appModel);
    const auto destinationIndex = appendTracks ? 1 : 0;
    // A whole row below the append row is still the append row.
    const auto rowOffset = belowContent ? 1.5 : 0.5;
    constexpr int dropTick = 960;
    const auto dropY = TracksEditorGlobal::trackHeight * (destinationIndex + rowOffset);
    const auto position =
        TestSupport::trackScenePoint(canvas, QPointF(TestSupport::trackSceneX(canvas, dropTick), dropY));
    QVERIFY(canvas->boundingRect().toRect().contains(position));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(paths[0]), QUrl::fromLocalFile(paths[1])});

    const auto initialPosition = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, 480), TracksEditorGlobal::trackHeight / 2));
    QVERIFY(canvas->boundingRect().toRect().contains(initialPosition));
    const auto cleanPreview = TestSupport::grabQuickItem(*canvas->window(), *canvas);
    QVERIFY(!cleanPreview.isNull());
    const auto initialScenePosition = canvas->mapToScene(initialPosition).toPoint();
    const auto scenePosition = canvas->mapToScene(position).toPoint();
    QDragEnterEvent preview(initialScenePosition, Qt::CopyAction, &mime, Qt::LeftButton,
                            Qt::NoModifier);
    QApplication::sendEvent(&editor, &preview);
    QVERIFY(preview.isAccepted());
    const auto firstPreview = TestSupport::grabQuickItem(*canvas->window(), *canvas);
    QVERIFY(firstPreview != cleanPreview);
    QDragMoveEvent move(scenePosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&editor, &move);
    QVERIFY(move.isAccepted());
    QVERIFY(TestSupport::grabQuickItem(*canvas->window(), *canvas) != firstPreview);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), original);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(existingTrack->clips().count(), 0);
    QDragLeaveEvent leave;
    QApplication::sendEvent(&editor, &leave);
    QVERIFY(leave.isAccepted());
    QCOMPARE(TestSupport::grabQuickItem(*canvas->window(), *canvas), cleanPreview);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), original);
    QVERIFY(!historyManager->canUndo());

    QDragEnterEvent enter(initialScenePosition, Qt::CopyAction, &mime, Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(&editor, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent finalMove(scenePosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&editor, &finalMove);
    QVERIFY(finalMove.isAccepted());
    QDropEvent drop(scenePosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&editor, &drop);
    QVERIFY(drop.isAccepted());
    QTRY_COMPARE(appModel->tracks().size(), destinationIndex + paths.size());
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QCOMPARE(appModel->tracks().first()->id(), existingId);
    QCOMPARE(appModel->tracks().last()->name(), QStringLiteral("second"));
    QCOMPARE(existingTrack->clips().count(), appendTracks ? 0 : 1);
    for (qsizetype index = 0; index < paths.size(); ++index) {
        const auto *track = appModel->tracks().at(destinationIndex + index);
        QCOMPARE(track->clips().count(), 1);
        const auto *clip = dynamic_cast<const AudioClip *>(*track->clips().begin());
        QVERIFY(clip);
        QCOMPARE(QFileInfo(clip->path()).canonicalFilePath(),
                 QFileInfo(paths[index]).canonicalFilePath());
        QCOMPARE(clip->start(), dropTick);
        QVERIFY(clip->length() > 0);
        QVERIFY(clip->audioInfo().frames > 0);
        auto item = TestSupport::trackClip(editor, clip->id());
        QVERIFY(item);
        QCOMPARE(item->start(), clip->start());
        QCOMPARE(item->length(), clip->length());
    }
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(historyManager->canUndo());
    historyManager->undo();
    QCOMPARE(appModel->tracks().size(), 1);
    QCOMPARE(appModel->tracks().first()->id(), existingId);
    QCOMPARE(appModel->tracks().first()->clips().count(), 0);
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(appModel->tracks().size(), destinationIndex + paths.size());
    QCOMPARE(appModel->tracks().first()->id(), existingId);
    QCOMPARE(appModel->tracks().first()->clips().count(), appendTracks ? 0 : 1);
    for (qsizetype index = 0; index < paths.size(); ++index) {
        const auto *track = appModel->tracks().at(destinationIndex + index);
        QCOMPARE(track->clips().count(), 1);
        const auto *clip = *track->clips().begin();
        QVERIFY(TestSupport::trackClip(editor, clip->id()));
        QCOMPARE(clip->start(), dropTick);
    }
    QTRY_VERIFY(taskManager->tasks().isEmpty());
}

void ApplicationGuiTests::droppingMidiAndAudioFilesUsesOneBatchDecision_data() {
    QTest::addColumn<bool>("accept");
    QTest::addColumn<bool>("importTempo");
    QTest::newRow("cancel-entire-mixed-batch") << false << true;
    QTest::newRow("first-midi-tempo-with-current-meter") << true << true;
    QTest::newRow("midi-meter-with-current-tempo") << true << false;
}

void ApplicationGuiTests::droppingMidiAndAudioFilesUsesOneBatchDecision() {
    QFETCH(bool, accept);
    QFETCH(bool, importTempo);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto firstMidi = directory.filePath(QStringLiteral("first.mid"));
    const auto secondMidi = directory.filePath(QStringLiteral("second.mid"));
    const auto audioPath = directory.filePath(QStringLiteral("audio.wav"));
    createImportFile(firstMidi, true);
    createImportFile(secondMidi, true, 103.0);
    if (QTest::currentTestFailed())
        return;
    const auto waveError = createWaveFixture(audioPath);
    QVERIFY2(waveError.isEmpty(), qPrintable(waveError));
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto releaseAudio = qScopeGuard([&] {
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    });
    TestSupport::TrackEditorWindow editor;
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    const auto previousDialogParent = WindowDialogs::defaultOwner();
    WindowDialogs::setDefaultOwner(&editor);
    const auto clearParent = qScopeGuard([&] {
        trackController->setPresentationWindow(nullptr);
        WindowDialogs::setDefaultOwner(previousDialogParent);
    });
    Automation::TrackDraftDto existing;
    existing.name = QStringLiteral("Drop destination");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, existing));
    const auto existingId = appModel->tracks().first()->id();
    editor.resize(1200, 600);

    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && canvas->width() > 600);
    QVERIFY(canvas->setViewScale(2.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*appModel);
    const auto originalTimeline = appModel->timeline();
    int decisions = 0;
    TestSupport::ModalDialogResponse<MidiBatchImportDialog> response([&](MidiBatchImportDialog &dialog) {
        ++decisions;
        QCOMPARE(decisions, 1);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeModel);
        QVERIFY(dialog.formItem() && QTest::qWaitForWindowExposed(&dialog));
        QCOMPARE(dialog.transientParent(), &editor);
        selectMidiCodec(dialog);
        if (QTest::currentTestFailed())
            return;
        if (accept && importTempo) {
            chooseCurrentMidiCodecFromPopup(dialog);
            if (QTest::currentTestFailed())
                return;
        }
        QCOMPARE(dialog.selectedCodec().toUpper(), QByteArrayLiteral("UTF-8"));
        auto *tempo = importControl(dialog, "projectImportTempo");
        auto *meter = importControl(dialog, "projectImportTimeSignature");
        QVERIFY(tempo && meter);
        QVERIFY(tempo->property("checked").toBool() && meter->property("checked").toBool());
        auto *unchecked = importTempo ? meter : tempo;
        unchecked->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&dialog, Qt::Key_Space);
        QCOMPARE(tempo->property("checked").toBool(), importTempo);
        QCOMPARE(meter->property("checked").toBool(), !importTempo);
        if (accept) {
            if (importTempo) {
                auto *encoding = importControl(dialog, "projectImportEncoding");
                QVERIFY(encoding);
                encoding->forceActiveFocus(Qt::TabFocusReason);
                QVERIFY(encoding->hasActiveFocus());
            }
            QTest::keyClick(&dialog, Qt::Key_Return);
        } else {
            QVERIFY(dialog.close());
        }
    });
    constexpr int dropTick = 960;
    const auto position = TestSupport::trackScenePoint(canvas,
        QPointF(TestSupport::trackSceneX(canvas, dropTick), TracksEditorGlobal::trackHeight / 2));
    QVERIFY(canvas->boundingRect().toRect().contains(position));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(firstMidi), QUrl::fromLocalFile(secondMidi),
                  QUrl::fromLocalFile(audioPath)});
    const auto scenePosition = canvas->mapToScene(position).toPoint();
    QDragEnterEvent enter(scenePosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&editor, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(scenePosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&editor, &drop);
    QVERIFY(drop.isAccepted());
    QTRY_VERIFY_WITH_TIMEOUT(decisions > 0, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(decisions, 1);
    if (!accept) {
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QCOMPARE(appModel->tracks().size(), 5);
    QCOMPARE(appModel->tracks().first()->id(), existingId);
    QCOMPARE(appModel->tracks().first()->name(), existing.name);
    // MIDI tempo uses an integer number of microseconds per quarter note.
    QVERIFY(qAbs(appModel->timeline().tempos().first().value - (importTempo ? 87.0 : 120.0)) <
            0.001);
    QCOMPARE(appModel->timeline().timeSignatures().first().numerator, importTempo ? 4 : 6);
    QCOMPARE(appModel->timeline().timeSignatures().first().denominator, importTempo ? 4 : 8);
    for (int index = 0; index < 4; ++index) {
        const auto *track = appModel->tracks().at(index);
        QCOMPARE(track->clips().count(), 1);
        const auto *clip = qobject_cast<SingingClip *>(*track->clips().begin());
        QVERIFY(clip);
        QCOMPARE(clip->notes().count(), 1);
        const auto *note = *clip->notes().begin();
        QCOMPARE(note->keyIndex(), index % 2 == 0 ? 60 : 64);
        QCOMPARE(note->localStart(), 240);
        QCOMPARE(note->length(), 480);
        QCOMPARE(note->lyric(),
                 index % 2 == 0 ? QStringLiteral("discard") : QStringLiteral("你好"));
        QVERIFY(TestSupport::trackClip(editor, clip->id()));
    }
    const auto *audioTrack = appModel->tracks().last();
    QCOMPARE(audioTrack->clips().count(), 1);
    const auto *audio = qobject_cast<AudioClip *>(*audioTrack->clips().begin());
    QVERIFY(audio);
    QCOMPARE(QFileInfo(audio->path()).canonicalFilePath(),
             QFileInfo(audioPath).canonicalFilePath());
    QCOMPARE(audio->start(), dropTick);
    QCOMPARE(audio->audioInfo().frames, 800);
    QVERIFY(qAbs(audio->length() - (importTempo ? 70 : 96)) <= 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeModel);
    QCOMPARE(appModel->timeline(), originalTimeline);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(appModel->tracks().size(), 5);
    QCOMPARE(appModel->tracks().first()->id(), existingId);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
}
