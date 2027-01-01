#include "tst_application_gui.h"
#include "AudioExportInputs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Controller/AudioDecodingController.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Audio/AudioExportProgressDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QQuickWindow>
#include <QtTest/QTest>

#include <sndfile.h>

#include <array>
#include <optional>
#include <utility>

using ExportInputs::AudioExporter;
using ExportInputs::AudioExporterConfig;
using ExportInputs::ExportControls;
using ExportInputs::exportItem;
using ExportInputs::exportButton;
using ExportInputs::clickControl;
using ExportInputs::resetExportPreferences;
using ExportInputs::pasteText;
using ExportInputs::chooseOption;
using ExportInputs::inspectExportPlan;

void ApplicationGuiTests::audioExportProgressAllowsPendingDecode() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto input = files.filePath(QStringLiteral("source.wav"));
    const auto error = createWaveFixture(input);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    auto &runtime = *context->m_coreRuntime;
    const auto release = qScopeGuard([&] {
        runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.length = audio.properties.clipLen = 480;
    audio.audioPath = input;
    Automation::TrackDraftDto track;
    track.clips = {audio};
    draft.tracks = {track};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), draft));
    // The worker completes during confirmation. Its result is needed by preparation.
    auto confirmation = std::make_unique<WindowDialogs::DialogExecution>(&runtime);
    auto *source = qobject_cast<AudioClip *>(*appModel->tracks().first()->clips().begin());
    QVERIFY(source);
    QTRY_VERIFY_WITH_TIMEOUT(audioDecodingController->hasPendingLoad(source->id()), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QVERIFY(source->audioInfo().peakCache.isEmpty());
    AudioExporter exporter(nullptr);
    AudioExporterConfig config;
    config.setFileDirectory(files.path());
    config.setFileName(QStringLiteral("delivery.wav"));
    exporter.setConfig(config);
    Audio::Internal::AudioExportProgressDialog progress(&exporter);
    confirmation.reset();
    progress.show();
    QCOMPARE(progress.modality(), Qt::WindowModal);
    const auto result = std::make_shared<std::optional<AudioExporter::Result>>();
    exporter.start([result](AudioExporter::Result value) { *result = value; });
    QTRY_VERIFY_WITH_TIMEOUT(result->has_value(), 10000);
    QVERIFY2(**result == AudioExporter::R_Ok, qPrintable(exporter.errorString()));
    QVERIFY(!source->audioInfo().peakCache.isEmpty());
    QVERIFY(QFileInfo(files.filePath(config.fileName())).size() > 0);
    progress.hide();
}

void ApplicationGuiTests::audioExportProgressFollowsTheTaskOutcome_data() {
    QTest::addColumn<bool>("clipping");
    QTest::addColumn<QString>("outcome");
    QTest::addColumn<bool>("closeWindow");
    QTest::addColumn<bool>("separated");
    QTest::newRow("clean") << false << QStringLiteral("success") << true << false;
    QTest::newRow("clipping-warning") << true << QStringLiteral("success") << false << false;
    QTest::newRow("clipping-in-selected-track")
        << true << QStringLiteral("success") << false << true;
    QTest::newRow("cancel-rendering") << false << QStringLiteral("cancel") << false << false;
    QTest::newRow("close-during-rendering")
        << false << QStringLiteral("cancel") << true << false;
    QTest::newRow("publication-blocked")
        << false << QStringLiteral("failure") << false << false;
    QTest::newRow("changed-during-confirmation")
        << false << QStringLiteral("changed") << false << false;
}

void ApplicationGuiTests::audioExportProgressFollowsTheTaskOutcome() {
    QFETCH(bool, clipping);
    QFETCH(QString, outcome);
    QFETCH(bool, closeWindow);
    QFETCH(bool, separated);
    resetExportPreferences();
    using Audio::Internal::AudioExportProgressDialog;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto inputPath = directory.filePath(QStringLiteral("input.wav"));
    const auto error = createWaveFixture(inputPath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QByteArray existingContents = "Preserve this file until export is confirmed";
    // Filled from the planned paths below: the separated mix tags each file with its
    // track, so the exported name is only known once the dialog composes it.
    QString outputPath;
    const auto readExisting = [&] {
        QFile file(outputPath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    auto &runtime = *context->m_coreRuntime;
    const auto originalSettings = runtime.settings().getSettings();
    QVERIFY(originalSettings);
    const auto releaseAudio = qScopeGuard([&] {
        runtime.settings().updateAudio({}, originalSettings.get().audio);
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QTest::qVerify(bool(reset), "document reset", "release the temporary audio document",
                       __FILE__, __LINE__);
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release the audio export fixture",
                       __FILE__, __LINE__);
        if (QTest::currentTestFailed()) {
            directory.setAutoRemove(false);
            qWarning() << "Audio export fixture retained at" << directory.path();
        }
    });
    auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Audio export");
    track.gain = clipping ? 12.0 : 0.0;
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.properties.name = QStringLiteral("Audio fixture");
    clip.properties.gain = clipping ? 12.0 : 0.0;
    clip.properties.length = 480;
    clip.properties.clipLen = 480;
    clip.audioPath = inputPath;
    track.clips.append(clip);
    if (separated)
        draft.tracks.append(Automation::TrackDraftDto{.name = QStringLiteral("Unselected")});
    draft.tracks.append(track);
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), draft));
    auto *sourceTrack = appModel->tracks().last();
    const Automation::TrackId sourceId(sourceTrack->id());
    auto *audio = qobject_cast<AudioClip *>(*sourceTrack->clips().begin());
    QVERIFY(audio);
    QTRY_VERIFY(audio->audioInfo().frames > 0 && !audio->audioInfo().peakCache.isEmpty() &&
                taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto contentBefore = TestSupport::projectSnapshot(*context->m_appModel);

    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ExportControls controls(dialog);
    QVERIFY(controls.exporter);

    auto *start = exportButton(dialog, AudioExportDialog::tr("Export"));
    QVERIFY(start);
    auto *keepOpen = exportItem(dialog, "audioExportKeepOpen");
    QVERIFY(keepOpen);
    QVERIFY(!keepOpen->property("checked").toBool());
    QSignalSpy succeeded(&dialog, &AudioExportDialog::exportFinished);
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    QSignalSpy failed(&dialog, &AudioExportDialog::exportFailed);
    QSignalSpy canceled(&dialog, &AudioExportDialog::exportCanceled);
    QSignalSpy dismissed(&dialog, &AudioExportDialog::exportDismissed);
    QSignalSpy accepted(&dialog, &QuickFormDialog::accepted);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    QVERIFY(chooseOption(controls.mixing, separated ? AudioExporterConfig::MO_Separated
                                                    : AudioExporterConfig::MO_Mixed));
    QVERIFY(chooseOption(controls.source,
                         separated ? AudioExporterConfig::SO_Custom : AudioExporterConfig::SO_All));
    if (separated) {
        clickControl(exportItem(dialog, "audioExportTrack-1"));
        QCOMPARE(dialog.configuration().source(), QList<int>{1});
    }
    pasteText(controls.directory, directory.path());
    pasteText(controls.fileName, QStringLiteral("exported.wav"));
    const auto planned = controls.exporter->dryRun();
    QCOMPARE(planned.size(), 1);
    outputPath = planned.first();
    QFile existing(outputPath);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write(existingContents), existingContents.size());
    existing.close();
    QVERIFY(!controls.exporter->warning().testFlag(AudioExporter::W_WillOverwrite));
    const bool verifyOverwriteRejection = outcome == QStringLiteral("success") && !clipping;
    QCOMPARE(readExisting(), existingContents);
    QCOMPARE(runtime.documentVersion(), before);

    const auto answerOverwrite = [&](bool allow) {
        clickControl(start);
        MessageDialog *warning = nullptr;
        QTRY_VERIFY((warning = TestSupport::visibleDialogForWindow<MessageDialog>(dialog)));
        QVERIFY(warning->message().contains(AudioExportDialog::tr("Continue to export?")));
        QVERIFY(warning->property("detailedText").toString().contains(outputPath));
        QCOMPARE(warning->modality(), Qt::WindowModal);
        QVERIFY(runtime.documentBusy(before.documentId));
        QVERIFY(started.isEmpty());
        QCOMPARE(readExisting(), existingContents);
        if (outcome == QStringLiteral("changed")) {
            QVERIFY(existing.open(QIODevice::WriteOnly));
            QCOMPARE(existing.write("external update"), qint64{15});
            existing.close();
        }
        const auto choice = AudioExportDialog::tr(allow ? "Continue" : "Cancel");
        QVERIFY(TestSupport::clickDialogButton(*warning, choice));
    };
    if (verifyOverwriteRejection) {
        answerOverwrite(false);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(!runtime.documentBusy(before.documentId));
        QVERIFY(started.isEmpty());
        QVERIFY(dialog.isVisible());
        QCOMPARE(readExisting(), existingContents);
        QCOMPARE(runtime.documentVersion(), before);
        inspectExportPlan(dialog, {outputPath}, AudioExporter::W_WillOverwrite);
        if (QTest::currentTestFailed())
            return;
    }

    QPointer<AudioExportProgressDialog> progress;
    bool observedRunningWindow = false;
    connect(&dialog, &AudioExportDialog::exportStarted, &dialog, [&] {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            if (auto *candidate = qobject_cast<AudioExportProgressDialog *>(window))
                progress = candidate;
        }
        QVERIFY(progress);
        QCOMPARE(progress->modality(), Qt::WindowModal);
        QCOMPARE(progress->transientParent(), dialog.transientParent() ? dialog.transientParent()
                                                                       : &dialog);
    });
    const auto releaseProgress = qScopeGuard([&] {
        if (progress)
            delete progress.data();
    });
    QTimer deadline;
    deadline.setSingleShot(true);
    bool timedOut = false;
    connect(&deadline, &QTimer::timeout, &dialog, [&] {
        timedOut = true;
        controls.exporter->cancel();
    });
    bool interrupted = false;
    bool checkedSource = false;
    if (separated) {
        connect(controls.exporter, &AudioExporter::clippingDetected, &dialog, [&] {
            if (!checkedSource) {
                auto edit = commandContext();
                edit.source = Automation::InvocationSource::PublicJsonRpc;
                const auto removal = runtime.project().removeTracks(edit, {sourceId});
                QVERIFY(!removal);
                QCOMPARE(removal.getError().code, Automation::AutomationErrorCode::Busy);
                checkedSource = true;
            }
        });
    }
    const auto backupPath = directory.filePath(QStringLiteral("previous-export.wav"));
    connect(controls.exporter, &AudioExporter::progressChanged, &dialog, [&](double value, int) {
        if (!observedRunningWindow && progress && !progress->isTerminal() && progress->isVisible()) {
            observedRunningWindow = true;
            auto *folder = exportButton(*progress, AudioExportProgressDialog::tr("Open Folder"));
            auto *close = exportButton(*progress, AudioExportProgressDialog::tr("Close"));
            QVERIFY(folder && !folder->isEnabled());
            QVERIFY(close && !close->isEnabled());
        }
        if (outcome == QStringLiteral("success") || interrupted || value <= 0 || value >= 1)
            return;
        interrupted = true;
        QVERIFY(progress && progress->isVisible());
        if (outcome == QStringLiteral("cancel")) {
            QPointer<QQuickItem> cancel =
                exportButton(*progress, AudioExportProgressDialog::tr("Cancel"));
            QVERIFY(cancel && cancel->isEnabled());
            if (closeWindow) {
                progress->close();
                QVERIFY(progress && progress->isVisible());
            } else {
                clickControl(cancel);
            }
            QVERIFY(!cancel || !cancel->isEnabled());
        } else {
            // Occupy the destination after rendering starts; publication must preserve it.
            QVERIFY(QFile::rename(outputPath, backupPath));
            QVERIFY(QDir().mkdir(outputPath));
            QFile marker(QDir(outputPath).filePath(QStringLiteral("keep.txt")));
            QVERIFY(marker.open(QIODevice::WriteOnly));
            QCOMPARE(marker.write("Keep this directory"), qint64{19});
        }
    });
    const auto verifyTaskCleanup = [&](Automation::AutomationTaskState expected) {
        QTRY_VERIFY(taskManager->tasks().isEmpty());
        const auto tasks = runtime.tasks().listTasks(before.documentId);
        QVERIFY(tasks);
        bool found = false;
        for (const auto &task : tasks.get()) {
            if (task.operationId != Automation::OperationIds::exports::audio::start)
                continue;
            QCOMPARE(task.state, expected);
            auto query = commandContext();
            query.validateOnly = true;
            const auto cleanup = runtime.audioExports().cleanup(query, task.taskId);
            QVERIFY(cleanup);
            QVERIFY(!cleanup.get().changed);
            found = true;
        }
        QVERIFY(found);
    };
    answerOverwrite(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(started.size(), 1);
    if (outcome == QStringLiteral("changed")) {
        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(progress && progress->isTerminal());
        QVERIFY(!observedRunningWindow);
        QCOMPARE(readExisting(), QByteArrayLiteral("external update"));
        QTest::keyClick(progress, Qt::Key_Escape);
        QTRY_VERIFY(progress.isNull() && dialog.isVisible());
        return;
    }
    deadline.start(15000);
    QTRY_VERIFY_WITH_TIMEOUT(!progress || progress->isTerminal() || timedOut, 15000);
    deadline.stop();
    QVERIFY(observedRunningWindow);
    QVERIFY2(!timedOut, "The audio export did not reach a terminal state");
    if (outcome != QStringLiteral("success")) {
        QVERIFY(interrupted);
        QVERIFY(succeeded.isEmpty());
        if (outcome == QStringLiteral("cancel")) {
            QCOMPARE(canceled.size(), 1);
            QVERIFY(failed.isEmpty());
            QCOMPARE(readExisting(), existingContents);
        } else {
            QVERIFY(progress);
            QCOMPARE(failed.size(), 1);
            QVERIFY(canceled.isEmpty());
            QVERIFY(!controls.exporter->errorString().isEmpty());
            QVERIFY(
                progress->title().contains(AudioExportProgressDialog::tr("Export failed")));
            QCOMPARE(progress->taskStatus(), TaskGlobal::Error);
            QVERIFY(progress->phase().contains(controls.exporter->errorString()));
            QFile backup(backupPath);
            QVERIFY(backup.open(QIODevice::ReadOnly));
            QCOMPARE(backup.readAll(), existingContents);
            QVERIFY(QFileInfo(QDir(outputPath).filePath(QStringLiteral("keep.txt"))).isFile());
            QTest::keyClick(progress, Qt::Key_Escape);
        }
        QTRY_VERIFY(progress.isNull() && dialog.isVisible());
        QCOMPARE(dismissed.size(), 1);
        QVERIFY(accepted.isEmpty());
        QVERIFY(QDir(directory.path())
                    .entryList({QStringLiteral("*.exporting")}, QDir::Files | QDir::Hidden)
                    .isEmpty());
        verifyTaskCleanup(outcome == QStringLiteral("cancel")
                              ? Automation::AutomationTaskState::Canceled
                              : Automation::AutomationTaskState::Failed);
        if (outcome == QStringLiteral("failure")) {
            pasteText(controls.fileName, QStringLiteral("retry.wav"));
            clickControl(start);
            QTRY_COMPARE_WITH_TIMEOUT(succeeded.size(), 1, 15000);
            QCOMPARE(started.size(), 2);
            QVERIFY(QFileInfo(directory.filePath(QStringLiteral("retry.wav"))).size() > 44);
            QVERIFY(progress);
            progress->close();
            QCOMPARE(accepted.size(), 1);
        }
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBefore);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QVERIFY(progress);
    QVERIFY2(failed.isEmpty(), qPrintable(controls.exporter->errorString()));
    QCOMPARE(succeeded.size(), 1);
    QVERIFY(!dialog.isVisible());
    QVERIFY(progress->isVisible());
    QVERIFY(!progress->isModal());
    QCOMPARE(progress->color(), dialog.color());
    QVERIFY(progress->title().contains(AudioExportProgressDialog::tr("Export finished")));
    auto *indicator = exportItem(*progress, "audioExportProgress");
    QVERIFY(indicator);
    QCOMPARE(indicator->property("value").toReal(), 100.0);
    QCOMPARE(indicator->property("taskStatus").toInt(),
             clipping ? TaskGlobal::Warning : TaskGlobal::Normal);
    auto *warnings = exportItem(*progress, "audioExportWarnings");
    QVERIFY(warnings);
    if (clipping) {
        QVERIFY(warnings->property("count").toInt() > 0);
        const auto message =
            separated ? AudioExportProgressDialog::tr("Clipping is detected in track %L1 \"%2\"")
                            .arg(2)
                            .arg(track.name)
                      : AudioExportProgressDialog::tr("Clipping is detected");
        QVERIFY(progress->warnings().contains(message));
        auto *toggle = exportItem(*progress, "audioExportWarningsToggle");
        QVERIFY(toggle);
        QVERIFY(!warnings->isVisible());
        clickControl(toggle);
        QVERIFY(warnings->isVisible());
        clickControl(toggle);
        QVERIFY(!warnings->isVisible());
    } else {
        QCOMPARE(warnings->property("count").toInt(), 0);
    }
    auto *close = exportButton(*progress, AudioExportProgressDialog::tr("Close"));
    QVERIFY(close && close->isVisible() && close->isEnabled());
    QVERIFY(!exportButton(*progress, AudioExportProgressDialog::tr("Cancel")));
    QVERIFY(QFileInfo(outputPath).isFile());
    QVERIFY(QFileInfo(outputPath).size() > 44);
    verifyTaskCleanup(Automation::AutomationTaskState::Succeeded);
    if (closeWindow)
        progress->close();
    else
        clickControl(close);
    QCOMPARE(dismissed.size(), 1);
    QCOMPARE(accepted.size(), 1);
    QTRY_VERIFY(progress.isNull());
    QVERIFY(!dialog.isVisible());
    if (separated)
        QVERIFY(checkedSource);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBefore);
    QVERIFY(!historyManager->canUndo());
}
