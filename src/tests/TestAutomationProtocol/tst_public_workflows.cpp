#include "tst_automation_protocol.h"

#include "Automation/Public/AdmissionController.h"
#include "Automation/Public/AutomationAccessPolicy.h"
#include "Automation/Public/AutomationFileGuard.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include "TestRuntime.h"
#include "../TestSupport/AsyncFileDomainSupport.h"

#include <lite/AutomationWire/PublicToolNames.h>
#include <lite/AutomationWire/PublicToolContract.h>
#include <lite/AutomationWire/JsonSchema.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtTest>

#include <filesystem>
#include <optional>
#include <utility>

using namespace Automation;

namespace {
    FileRuntimeServices projectFormats() {
        FileRuntimeServices services;
        services.listProjectFormats = [] {
            return QList<ProjectFormatDto>{
                {.id = QStringLiteral("dspx"),
                 .displayName = QStringLiteral("DSPX"),
                 .extensions = {QStringLiteral("*.dspx")},
                 .canOpen = true,
                 .canImport = true},
                {.id = QStringLiteral("midi"),
                 .displayName = QStringLiteral("MIDI"),
                 .extensions = {QStringLiteral("*.mid")},
                 .canOpen = true,
                 .canImport = true},
            };
        };
        return services;
    }

    QJsonObject commandArguments(const DocumentVersion &version) {
        return {
            {QStringLiteral("document_id"),   version.documentId.toString()        },
            {QStringLiteral("base_revision"), static_cast<qint64>(version.revision)}
        };
    }

    CommandContext commandContext(CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(), .source = InvocationSource::Test};
    }

    QString errorMessage(const AutomationResult<QJsonObject> &result) {
        return result ? QString() : result.getError().fieldPath + QStringLiteral(": ") +
                                         result.getError().message;
    }

    bool writeFile(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
               file.write(bytes) == bytes.size();
    }

    TrackDraftDto lyricTrack() {
        ClipDraftDto clip;
        clip.type = ClipDraftDto::Type::Singing;
        clip.properties.name = QStringLiteral("Phrase");
        clip.properties.length = 3840;
        clip.properties.clipLen = 3840;
        const QStringList lyrics{QStringLiteral("old-a"), QStringLiteral("-"),
                                 QStringLiteral("old-b"), QStringLiteral("old-c")};
        for (qsizetype index = 0; index < lyrics.size(); ++index) {
            NoteDraftDto note;
            note.localStart = static_cast<int>(index) * 480;
            note.length = 240;
            note.keyIndex = 60;
            note.lyric = lyrics.at(index);
            note.language = QStringLiteral("eng");
            clip.notes.append(note);
        }
        TrackDraftDto track;
        track.name = QStringLiteral("Lead");
        track.singerInfo = SingerInfo(
            {QStringLiteral("fixture"), QStringLiteral("fixture-package"), QVersionNumber(1, 0)},
            QStringLiteral("Fixture"), {},
            {LanguageInfo(QStringLiteral("cmn"), QStringLiteral("Chinese"), QStringLiteral("g2p")),
             LanguageInfo(QStringLiteral("eng"), QStringLiteral("English"), QStringLiteral("g2p"))},
            QStringLiteral("cmn"));
        track.singerInfo.setResolutionState(ResolutionState::Resolved);
        track.clips.append(clip);
        return track;
    }

    class RegistryFixture {
    public:
        RegistryFixture()
            : runtimeFixture({}, {}, projectFormats()),
              runtime(runtimeFixture.runtime()), access(AutomationWire::ControlLevel::L3) {
            runtimeFixture.model().newProject();
        }

        PublicAutomationHostServices captureBatch() {
            PublicAutomationHostServices services;
            services.importDocuments = [this](const PublicDocumentBatchImportRequest &request) {
                batches.append(request);
                return AutomationResult<TaskAcceptedResult>(
                    TaskAcceptedResult{{}, request.command.expected, true});
            };
            return services;
        }

        void verifyHistorySnapshots(PublicAutomationRegistry &registry,
                                    const QList<QJsonObject> &checkpoints,
                                    const ActionSequence *initialUndo) {
            for (qsizetype index = checkpoints.size() - 2; index >= 0; --index) {
                const auto before = runtime.documentVersion();
                const auto undone =
                    registry.invoke(QStringLiteral("history.undo"), commandArguments(before));
                QVERIFY2(undone, qPrintable(errorMessage(undone)));
                QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
                QCOMPARE(TestSupport::projectSnapshot(runtimeFixture.model()),
                         checkpoints.at(index));
            }
            QCOMPARE(runtimeFixture.history()->nextUndoEntry(), initialUndo);
            for (qsizetype index = 1; index < checkpoints.size(); ++index) {
                const auto before = runtime.documentVersion();
                const auto redone =
                    registry.invoke(QStringLiteral("history.redo"), commandArguments(before));
                QVERIFY2(redone, qPrintable(errorMessage(redone)));
                QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
                QCOMPARE(TestSupport::projectSnapshot(runtimeFixture.model()),
                         checkpoints.at(index));
            }
        }

        AutomationTestSupport::TestRuntime runtimeFixture;
        CoreRuntime &runtime;
        AutomationAccessPolicy access;
        AutomationFileGuard fileGuard;
        AdmissionController admission;
        QList<PublicDocumentBatchImportRequest> batches;
    };
}

void AutomationProtocolTests::publicExtractionAuthorizesAndRoutesOptions_data() {
    QTest::addColumn<bool>("pitch");
    QTest::newRow("pitch") << true;
    QTest::newRow("midi") << false;
}

void AutomationProtocolTests::publicExtractionAuthorizesAndRoutesOptions() {
    QFETCH(bool, pitch);
    AutomationAsyncFileTests::RuntimeHarness harness;
    QVERIFY(harness.isReady());
    auto &runtime = harness.runtime();
    const auto path = harness.temporaryPath(QStringLiteral("source.wav"));
    QVERIFY(writeFile(path, QByteArrayLiteral("controlled extraction source")));
    auto *audio =
        qobject_cast<AudioClip *>(harness.model().findClipById(harness.audioClipId().value()));
    QVERIFY(audio);
    QVERIFY(runtime.project().applyResolvedAudioPath(harness.context(), harness.audioClipId(),
                                                     audioAssetSnapshotDto(*audio), path,
                                                     AudioClip::PathStatus::Normal));
    AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    AutomationFileGuard fileGuard;
    AdmissionController admission;
    PublicAutomationRegistry registry(runtime, access, fileGuard, admission);
    const auto before = runtime.documentVersion();
    const auto original = TestSupport::projectSnapshot(harness.model());
    const auto *beforeUndo = HistoryManager::instance()->nextUndoEntry();
    const auto tasksBefore = runtime.automationTasks().size();
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("source_audio_clip_id"), harness.audioClipId().value());
    const auto tool =
        pitch ? QStringLiteral("extract.pitch.start") : QStringLiteral("extract.midi.start");
    if (pitch) {
        arguments.insert(QStringLiteral("target_singing_clip_id"), harness.singingClipId().value());
        arguments.insert(QStringLiteral("options"),
                         QJsonObject{
                             {QStringLiteral("model_id"), QStringLiteral("pitch-fixture")}
        });
    } else {
        arguments.insert(QStringLiteral("destination"),
                         QJsonObject{
                             {QStringLiteral("mode"),            QStringLiteral("merge_into_clip")},
                             {QStringLiteral("target_track_id"), harness.trackId().value()        },
                             {QStringLiteral("target_clip_id"),  harness.singingClipId().value()  },
                             {QStringLiteral("start"),           120                              }
        });
        arguments.insert(QStringLiteral("options"),
                         QJsonObject{
                             {QStringLiteral("model_id"),            QStringLiteral("midi-fixture")     },
                             {QStringLiteral("default_language"),    QStringLiteral("cmn")              },
                             {QStringLiteral("default_lyric"),       QStringLiteral("test")             },
                             {QStringLiteral("client_ref"),          QStringLiteral("public-extraction")},
                             {QStringLiteral("minimum_note_length"), 120                                }
        });
    }
    const auto denied = registry.invoke(tool, arguments);
    QVERIFY(!denied);
    QCOMPARE(denied.getError().code, AutomationErrorCode::PermissionDenied);
    QCOMPARE(harness.pitchPrepareCount + harness.midiPrepareCount, 0);
    QCOMPARE(runtime.automationTasks().size(), tasksBefore);
    QCOMPARE(harness.extractionScheduler.pendingCount(), 0);
    QCOMPARE(TestSupport::projectSnapshot(harness.model()), original);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(HistoryManager::instance()->nextUndoEntry(), beforeUndo);
    QVERIFY(fileGuard.addSessionGrant(path, FileAccessPurpose::Read));
    const auto accepted = registry.invoke(tool, arguments);
    QVERIFY2(accepted, qPrintable(errorMessage(accepted)));
    const auto taskId =
        TaskId::fromString(accepted.get().value(QStringLiteral("task_id")).toString());
    QVERIFY(!taskId.isNull());
    QCOMPARE(harness.pitchPrepareCount + harness.midiPrepareCount, 1);
    QCOMPARE(TestSupport::projectSnapshot(harness.model()), original);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(harness.extractionScheduler.runNext());
    if (pitch) {
        const auto state = harness.pitchStates.last();
        QCOMPARE(state->input.modelId, QStringLiteral("pitch-fixture"));
        QCOMPARE(state->input.audioClipId, harness.audioClipId());
        QCOMPARE(state->input.singingClipId, harness.singingClipId());
        QCOMPARE(state->input.audioPath, path);
        QVERIFY(!state->input.showProgressDialog);
        state->complete({.state = ExtractionBackendState::Succeeded,
                         .segments = {{.globalStartTick = 20, .values = {60.0, 60.5}}}});
    } else {
        const auto state = harness.midiStates.last();
        const auto &input = state->input;
        QCOMPARE(input.modelId, QStringLiteral("midi-fixture"));
        QCOMPARE(input.audioPath, path);
        QCOMPARE(input.defaultLanguage, QStringLiteral("cmn"));
        QCOMPARE(input.defaultLyric, QStringLiteral("test"));
        QCOMPARE(input.clientRef, QStringLiteral("public-extraction"));
        QCOMPARE(input.minimumNoteLength, std::optional<int>(120));
        QCOMPARE(input.destinationMode, QStringLiteral("merge_into_clip"));
        QCOMPARE(input.targetTrackId, std::optional(harness.trackId()));
        QCOMPARE(input.targetClipId, std::optional(harness.singingClipId()));
        QCOMPARE(input.targetStart, 120);
        QVERIFY(!input.showProgressDialog);
        state->complete({
            .state = ExtractionBackendState::Succeeded,
            .notes = {{.keyIndex = 60, .localStart = 240, .length = 60},
                      {.keyIndex = 62, .localStart = 480, .length = 240}}
        });
        const auto *target = qobject_cast<SingingClip *>(
            harness.model().findClipById(harness.singingClipId().value()));
        QVERIFY(target);
        QCOMPARE(target->notes().count(), 2);
        const auto project = runtime.project().getProject(before.documentId);
        QVERIFY(project);
        const ClipSnapshotDto *destination = nullptr;
        for (const auto &track : project.get().tracks) {
            for (const auto &clip : track.clips) {
                if (clip.id == harness.singingClipId())
                    destination = &clip;
            }
        }
        QVERIFY(destination);
        const auto &notes = destination->data.notes;
        QCOMPARE(notes.size(), 2);
        QCOMPARE(notes.last().localStart, 600);
        QCOMPARE(notes.last().keyIndex, 62);
        QCOMPARE(notes.last().lyric, QStringLiteral("test"));
        // The requested default language describes the extracted notes.
        QCOMPARE(notes.last().language, QStringLiteral("cmn"));
    }
    const auto terminal =
        registry.invoke(QStringLiteral("tasks.get"),
                        {
                            {QStringLiteral("scope"),       QStringLiteral("document")  },
                            {QStringLiteral("document_id"), before.documentId.toString()},
                            {QStringLiteral("task_id"),     taskId.toString()           }
    });
    QVERIFY2(terminal, qPrintable(errorMessage(terminal)));
    QCOMPARE(terminal.get().value(QStringLiteral("state")).toString(), QStringLiteral("succeeded"));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QVERIFY(runtime.history().undo(harness.context()));
    QCOMPARE(TestSupport::projectSnapshot(harness.model()), original);
    QCOMPARE(HistoryManager::instance()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::batchImportRouting_data() {
    QTest::addColumn<QString>("policy");
    QTest::newRow("atomic") << QStringLiteral("atomic");
    QTest::newRow("best-effort") << QStringLiteral("best_effort");
}

void AutomationProtocolTests::batchImportRouting() {
    QFETCH(QString, policy);
    RegistryFixture fixture;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(fixture.fileGuard.setConfiguredRoots({directory.path()}));
    const auto midiPath = directory.filePath(QStringLiteral("phrase.mid"));
    const auto projectPath = directory.filePath(QStringLiteral("phrase.dspx"));
    QVERIFY(writeFile(midiPath, QByteArrayLiteral("deferred MIDI input")));
    QVERIFY(writeFile(projectPath, QByteArrayLiteral("deferred project input")));
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission, fixture.captureBatch());
    const auto before = fixture.runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("validate_only"), true);
    arguments.insert(QStringLiteral("failure_policy"), policy);
    arguments.insert(QStringLiteral("items"), QJsonArray{
        QJsonObject{{QStringLiteral("path"), midiPath},
                    {QStringLiteral("options"), QJsonObject{
                         {QStringLiteral("encoding"), QStringLiteral("utf-8")},
                         {QStringLiteral("import_tempo"), false},
                         {QStringLiteral("import_time_signatures"), false}}}},
        QJsonObject{{QStringLiteral("path"), midiPath},
                    {QStringLiteral("format_id"), QStringLiteral("dspx")}},
        QJsonObject{{QStringLiteral("path"), projectPath},
                    {QStringLiteral("options"), QJsonObject{
                         {QStringLiteral("encoding"), QStringLiteral("UTF-8")}}}},
    });
    const auto result = registry.invoke(QStringLiteral("documents.import_batch"), arguments,
                                        {.clientId = QStringLiteral("batch-client"),
                                         .source = InvocationSource::PublicJsonRpc});
    QVERIFY2(result, qPrintable(errorMessage(result)));
    QCOMPARE(fixture.batches.size(), 1);
    const auto &request = fixture.batches.first();
    QCOMPARE(request.failurePolicy, policy == QStringLiteral("atomic")
                                        ? PublicBatchFailurePolicy::Atomic
                                        : PublicBatchFailurePolicy::BestEffort);
    QCOMPARE(request.command.expected, before);
    QVERIFY(request.command.validateOnly);
    QCOMPARE(request.command.clientId, QStringLiteral("batch-client"));
    QCOMPARE(request.command.source, InvocationSource::PublicJsonRpc);
    QCOMPARE(request.items.size(), 3);
    const auto &valid = request.items.at(0);
    QCOMPARE(valid.canonicalPath, QFileInfo(midiPath).canonicalFilePath());
    QCOMPARE(valid.formatId, QStringLiteral("midi"));
    QCOMPARE(valid.options.value(QStringLiteral("encoding")).toString().compare(
                 QStringLiteral("UTF-8"), Qt::CaseInsensitive), 0);
    QCOMPARE(valid.options.value(QStringLiteral("import_tempo")).toBool(), false);
    QCOMPARE(valid.options.value(QStringLiteral("import_time_signatures")).toBool(), false);
    QVERIFY(!valid.validationError);
    QVERIFY(valid.revalidatePlan);
    const auto authorized = valid.revalidatePlan();
    QVERIFY(authorized);
    QVERIFY(!authorized.get());
    QVERIFY(request.items.at(1).validationError);
    QCOMPARE(request.items.at(1).validationError->fieldPath, QStringLiteral("items.format_id"));
    QVERIFY(request.items.at(2).validationError);
    QCOMPARE(request.items.at(2).validationError->fieldPath,
             QStringLiteral("items.options.encoding"));

    QTemporaryDir outside;
    QVERIFY(outside.isValid());
    const auto outsidePath = outside.filePath(QStringLiteral("private.dspx"));
    QVERIFY(writeFile(outsidePath, QByteArrayLiteral("private")));
    arguments.insert(QStringLiteral("items"), QJsonArray{
        QJsonObject{{QStringLiteral("path"), midiPath}},
        QJsonObject{{QStringLiteral("path"), outsidePath}},
    });
    const auto restricted = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
    if (policy == QStringLiteral("atomic")) {
        QVERIFY(!restricted);
        QCOMPARE(restricted.getError().code, AutomationErrorCode::PermissionDenied);
        QCOMPARE(fixture.batches.size(), 1);
    } else {
        QVERIFY2(restricted, qPrintable(errorMessage(restricted)));
        QCOMPARE(fixture.batches.size(), 2);
        const auto &items = fixture.batches.last().items;
        QVERIFY(!items.first().validationError);
        QVERIFY(items.last().validationError);
        QCOMPARE(items.last().validationError->code, AutomationErrorCode::PermissionDenied);
        QCOMPARE(items.last().validationError->fieldPath, QStringLiteral("items[1].path"));
        QVERIFY(items.last().canonicalPath.isEmpty());
    }
    QCOMPARE(fixture.runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QVERIFY(!fixture.runtimeFixture.history()->canUndo());
}

void AutomationProtocolTests::batchImportPlanRevalidation() {
    RegistryFixture fixture;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(fixture.fileGuard.setConfiguredRoots({directory.path()}));
    QVERIFY(fixture.runtime.project().insertTrack(commandContext(fixture.runtime), 0,
                                                  lyricTrack()));
    const auto projectPath = directory.filePath(QStringLiteral("planned.dspx"));
    QString failure;
    DspxProjectConverter converter;
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission, fixture.captureBatch());
    const auto before = fixture.runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    const auto midiPath = directory.filePath(QStringLiteral("broken.mid"));
    QVERIFY(writeFile(projectPath, QByteArrayLiteral("invalid project")));
    QVERIFY(writeFile(midiPath, QByteArrayLiteral("invalid midi")));
    const auto inspectInvalid = [&](const QString &path) {
        const auto result =
            registry.invoke(QStringLiteral("formats.inspect"),
                            {
                                {QStringLiteral("path"),    path                    },
                                {QStringLiteral("purpose"), QStringLiteral("import")}
        });
        QVERIFY(!result);
        QCOMPARE(result.getError().code, AutomationErrorCode::FormatUnsupported);
        QCOMPARE(result.getError().fieldPath, QStringLiteral("path"));
    };
    inspectInvalid(projectPath);
    inspectInvalid(midiPath);
    QCOMPARE(fixture.runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
    QVERIFY(fixture.batches.isEmpty());
    QVERIFY2(converter.save(projectPath, &fixture.runtimeFixture.model(), failure),
             qPrintable(failure));
    const auto inspection =
        registry.invoke(QStringLiteral("formats.inspect"),
                        {
                            {QStringLiteral("path"),    projectPath             },
                            {QStringLiteral("purpose"), QStringLiteral("import")}
    });
    QVERIFY2(inspection, qPrintable(errorMessage(inspection)));
    QCOMPARE(inspection.get().value(QStringLiteral("format_id")).toString(),
             QStringLiteral("dspx"));
    QCOMPARE(inspection.get()
                 .value(QStringLiteral("sources"))
                 .toArray()
                 .first()
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("Lead"));
    QCOMPARE(inspection.get().value(QStringLiteral("lyrics_preview")).toArray(),
             (QJsonArray{QStringLiteral("old-a"), QStringLiteral("-"), QStringLiteral("old-b"),
                         QStringLiteral("old-c")}));
    const auto digest = inspection.get().value(QStringLiteral("plan_digest")).toString();
    QVERIFY(!digest.isEmpty());
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("validate_only"), true);
    arguments.insert(QStringLiteral("failure_policy"), QStringLiteral("atomic"));
    arguments.insert(QStringLiteral("items"), QJsonArray{QJsonObject{
        {QStringLiteral("path"), projectPath}, {QStringLiteral("plan_digest"), digest}}});
    const auto accepted = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
    QVERIFY2(accepted, qPrintable(errorMessage(accepted)));
    QCOMPARE(fixture.batches.size(), 1);
    const auto originalItem = fixture.batches.first().items.first();
    QVERIFY(!originalItem.validationError);
    QVERIFY(originalItem.revalidatePlan);
    const auto snapshot = originalItem.revalidatePlan();
    QVERIFY(snapshot);
    QVERIFY(snapshot.get());
    QFile original(projectPath);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(*snapshot.get(), original.readAll());
    original.close();

    // A valid source edit must invalidate the inspected bytes even if its preview is unchanged.
    QVERIFY(writeFile(projectPath, *snapshot.get() + QByteArrayLiteral("\n")));
    const auto stale = originalItem.revalidatePlan();
    QVERIFY(!stale);
    QCOMPARE(stale.getError().code, AutomationErrorCode::InvalidArgument);
    QCOMPARE(stale.getError().fieldPath, QStringLiteral("items.plan_digest"));
    const auto staleRequest = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
    QVERIFY2(staleRequest, qPrintable(errorMessage(staleRequest)));
    QVERIFY(fixture.batches.last().items.first().validationError);
    QCOMPARE(fixture.batches.last().items.first().validationError->fieldPath,
             QStringLiteral("items.plan_digest"));

    const auto inspectedAgain = registry.invoke(
        QStringLiteral("formats.inspect"),
        {{QStringLiteral("path"), projectPath},
         {QStringLiteral("purpose"), QStringLiteral("import")}});
    QVERIFY2(inspectedAgain, qPrintable(errorMessage(inspectedAgain)));
    QVERIFY(inspectedAgain.get().value(QStringLiteral("plan_digest")).toString() != digest);
    arguments.insert(QStringLiteral("items"), QJsonArray{QJsonObject{
        {QStringLiteral("path"), projectPath},
        {QStringLiteral("plan_digest"),
         inspectedAgain.get().value(QStringLiteral("plan_digest"))}}});
    const auto renewed = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
    QVERIFY2(renewed, qPrintable(errorMessage(renewed)));
    const auto renewedItem = fixture.batches.last().items.first();
    QVERIFY(!renewedItem.validationError);
    QTemporaryDir revoked;
    QVERIFY(revoked.isValid());
    QVERIFY(fixture.fileGuard.setConfiguredRoots({revoked.path()}));
    const auto denied = renewedItem.revalidatePlan();
    QVERIFY(!denied);
    QCOMPARE(denied.getError().code, AutomationErrorCode::PermissionDenied);
    QCOMPARE(denied.getError().fieldPath, QStringLiteral("items.path"));
    QCOMPARE(fixture.runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::publicVoiceQueriesDescribeOnlyVoiceState() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto &track = project.get().tracks.first();
    const auto &clip = track.clips.first();
    QCOMPARE(track.data.singerInfo.defaultLanguage(), QStringLiteral("cmn"));

    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    const auto trackResult =
        registry.invoke(AutomationWire::PublicToolNames::tracks_get,
                        {
                            {QStringLiteral("document_id"), before.documentId.toString()},
                            {QStringLiteral("track_id"),    track.id.value()            }
    });
    QVERIFY2(trackResult, qPrintable(errorMessage(trackResult)));
    const auto clipResult =
        registry.invoke(AutomationWire::PublicToolNames::clips_get,
                        {
                            {QStringLiteral("document_id"), before.documentId.toString()},
                            {QStringLiteral("clip_id"),     clip.id.value()             }
    });
    QVERIFY2(clipResult, qPrintable(errorMessage(clipResult)));
    const auto trackVoice = trackResult.get()
                                .value(QStringLiteral("snapshot"))
                                .toObject()
                                .value(QStringLiteral("voice_context"))
                                .toObject();
    const auto clipVoice = clipResult.get()
                               .value(QStringLiteral("snapshot"))
                               .toObject()
                               .value(QStringLiteral("voice_context"))
                               .toObject();
    QVERIFY(trackVoice.value(QStringLiteral("available")).toBool());
    QVERIFY(clipVoice.value(QStringLiteral("inherits_track")).toBool());
    // Nothing declares a clip language any more, so neither query may invent
    // one from the singer. Fill Lyric derives its default from the notes.
    QVERIFY(!trackVoice.contains(QStringLiteral("input_language")));
    QVERIFY(!clipVoice.contains(QStringLiteral("input_language")));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::fillLyricsOptions_data() {
    QTest::addColumn<QString>("splitter");
    QTest::addColumn<QString>("languageMode");
    QTest::addColumn<bool>("skipSlur");
    QTest::newRow("character-explicit-skip-slur")
        << QStringLiteral("character") << QStringLiteral("explicit") << true;
    QTest::newRow("auto-follow-singer")
        << QStringLiteral("auto") << QStringLiteral("unspecified") << false;
}

void AutomationProtocolTests::fillLyricsOptions() {
    QFETCH(QString, splitter);
    QFETCH(QString, languageMode);
    QFETCH(bool, skipSlur);
    const auto configs = QFINDTESTDATA("../../app/Modules/FillLyric/configs");
    QVERIFY(!configs.isEmpty());
    const auto root = std::filesystem::path(configs.toStdU16String());
    QVERIFY(FillLyric::TextSplitter::init(root / "splitter"));
    QVERIFY(FillLyric::TextTagger::init(root / "tagger", root / "tagger"));
    RegistryFixture fixture;
    QVERIFY(fixture.runtime.project().insertTrack(commandContext(fixture.runtime), 0,
                                                  lyricTrack()));
    const auto project =
        fixture.runtime.project().getProject(fixture.runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first();
    const auto originalNotes =
        fixture.runtime.notes().getNotes(project.get().document.documentId, clip.id);
    QVERIFY(originalNotes);
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    if (splitter == QStringLiteral("character")) {
        const auto rejectSelection = [&](const QJsonArray &selection, AutomationErrorCode code,
                                         const QString &fieldPath) {
            const auto version = fixture.runtime.documentVersion();
            const auto model = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
            const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
            const auto canRedo = fixture.runtimeFixture.history()->canRedo();
            auto request = commandArguments(version);
            request.insert(QStringLiteral("clip_id"), clip.id.value());
            request.insert(QStringLiteral("note_ids"), selection);
            request.insert(QStringLiteral("text"), QStringLiteral("你好"));
            const auto rejected = registry.invoke(QStringLiteral("notes.fill_lyrics"), request);
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code, code);
            QCOMPARE(rejected.getError().fieldPath, fieldPath);
            QCOMPARE(fixture.runtime.documentVersion(), version);
            QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), model);
            QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
            QCOMPARE(fixture.runtimeFixture.history()->canRedo(), canRedo);
        };
        const auto removedId = originalNotes.get().first().id;
        rejectSelection(QJsonArray{removedId.value(), removedId.value()},
                        AutomationErrorCode::InvalidArgument, QStringLiteral("note_ids"));
        if (QTest::currentTestFailed())
            return;
        QVERIFY(fixture.runtime.notes().removeNotes(commandContext(fixture.runtime), clip.id,
                                                    {removedId}));
        rejectSelection(QJsonArray{removedId.value(), originalNotes.get().last().id.value()},
                        AutomationErrorCode::NotFound, {});
        if (QTest::currentTestFailed())
            return;
        QVERIFY(fixture.runtime.history().undo(commandContext(fixture.runtime)));
        QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    }
    const auto before = fixture.runtime.documentVersion();
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    QJsonArray noteIds;
    for (auto it = originalNotes.get().crbegin(); it != originalNotes.get().crend(); ++it)
        noteIds.append(it->id.value());
    QJsonObject language{{QStringLiteral("mode"), languageMode}};
    if (languageMode == QStringLiteral("explicit"))
        language.insert(QStringLiteral("language_id"), QStringLiteral("cmn"));
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("clip_id"), clip.id.value());
    arguments.insert(QStringLiteral("note_ids"), noteIds);
    arguments.insert(QStringLiteral("text"), QStringLiteral("你好"));
    arguments.insert(QStringLiteral("options"), QJsonObject{
        {QStringLiteral("splitter_id"), splitter}, {QStringLiteral("skip_slur"), skipSlur},
        {QStringLiteral("language"), language}});
    const auto result = registry.invoke(QStringLiteral("notes.fill_lyrics"), arguments);
    QVERIFY2(result, qPrintable(errorMessage(result)));
    QCOMPARE(fixture.runtime.documentVersion().revision, before.revision + 1);
    const auto notes = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(notes);
    QCOMPARE(notes.get().at(0).data.lyric, QStringLiteral("你"));
    QCOMPARE(notes.get().at(skipSlur ? 2 : 1).data.lyric, QStringLiteral("好"));
    // A detected language is declared even when it equals the singer default, so
    // a later singer change reports a conflict instead of silently
    // reinterpreting the note.
    QCOMPARE(notes.get().at(0).data.language, QStringLiteral("cmn"));
    QCOMPARE(notes.get().at(skipSlur ? 2 : 1).data.language, notes.get().at(0).data.language);
    QCOMPARE(notes.get().at(skipSlur ? 1 : 2).data.lyric,
             originalNotes.get().at(skipSlur ? 1 : 2).data.lyric);
    QCOMPARE(notes.get().at(3).data.lyric, QStringLiteral("old-c"));
    const auto beforeSearch = fixture.runtime.documentVersion();
    const auto found = registry.invoke(QStringLiteral("notes.search"),
                                       {
                                           {"document_id", before.documentId.toString()},
                                           {"clip_id",     clip.id.value()             },
                                           {"query",       QStringLiteral("好")        },
                                           {"mode",        "exact"                     }
    });
    QVERIFY2(found, qPrintable(errorMessage(found)));
    const auto matches = found.get().value(QStringLiteral("matches")).toArray();
    QCOMPARE(matches.size(), 1);
    const auto match = matches.first().toObject();
    QCOMPARE(match.value(QStringLiteral("note_id")).toInt(),
             notes.get().at(skipSlur ? 2 : 1).id.value());
    QCOMPARE(match.value(QStringLiteral("local_start")).toInt(),
             notes.get().at(skipSlur ? 2 : 1).data.localStart);
    QCOMPARE(fixture.runtime.documentVersion(), beforeSearch);
    auto languageArguments = commandArguments(beforeSearch);
    languageArguments.insert(QStringLiteral("clip_id"), clip.id.value());
    languageArguments.insert(QStringLiteral("note_ids"),
                             QJsonArray{match.value(QStringLiteral("note_id"))});
    languageArguments.insert(QStringLiteral("language"),
                             QJsonObject{
                                 {"mode",        "explicit"},
                                 {"language_id", "eng"     }
    });
    const auto changedLanguage =
        registry.invoke(QStringLiteral("notes.set_language"), languageArguments);
    QVERIFY2(changedLanguage, qPrintable(errorMessage(changedLanguage)));
    const auto afterLanguage = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(afterLanguage);
    QCOMPARE(afterLanguage.get().at(skipSlur ? 2 : 1).data.language, QStringLiteral("eng"));
    QCOMPARE(afterLanguage.get().first().data.language, notes.get().first().data.language);
    QCOMPARE(afterLanguage.get().at(skipSlur ? 2 : 1).data.lyric, QStringLiteral("好"));
    QVERIFY(fixture.runtime.history().undo(commandContext(fixture.runtime)));
    QVERIFY(fixture.runtime.history().undo(commandContext(fixture.runtime)));
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
    const auto restored = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(restored);
    for (qsizetype index = 0; index < originalNotes.get().size(); ++index) {
        QCOMPARE(restored.get().at(index).data.lyric, originalNotes.get().at(index).data.lyric);
        QCOMPARE(restored.get().at(index).data.language,
                 originalNotes.get().at(index).data.language);
    }
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
}

void AutomationProtocolTests::fillLyricsDerivesLanguageFromNotes_data() {
    QTest::addColumn<QString>("noteLanguage");
    QTest::addColumn<QString>("splitter");
    QTest::addColumn<QString>("languageMode");
    QTest::addColumn<QString>("expectedLanguage");
    QTest::newRow("omitted-options-follows-notes")
        << QStringLiteral("yue") << QString() << QString() << QStringLiteral("yue");
    QTest::newRow("omitted-language-follows-notes")
        << QStringLiteral("yue") << QStringLiteral("character") << QString()
        << QStringLiteral("yue");
    QTest::newRow("silent-notes-detect-from-singer")
        << QString() << QString() << QString() << QStringLiteral("cmn");
    QTest::newRow("explicit-overrides-notes")
        << QStringLiteral("yue") << QStringLiteral("auto") << QStringLiteral("explicit")
        << QStringLiteral("cmn");
    QTest::newRow("unspecified-detects-from-singer")
        << QStringLiteral("yue") << QStringLiteral("auto") << QStringLiteral("unspecified")
        << QStringLiteral("cmn");
}

void AutomationProtocolTests::fillLyricsDerivesLanguageFromNotes() {
    QFETCH(QString, noteLanguage);
    QFETCH(QString, splitter);
    QFETCH(QString, languageMode);
    QFETCH(QString, expectedLanguage);
    const auto configs = QFINDTESTDATA("../../app/Modules/FillLyric/configs");
    QVERIFY(!configs.isEmpty());
    const auto root = std::filesystem::path(configs.toStdU16String());
    QVERIFY(FillLyric::TextSplitter::init(root / "splitter"));
    QVERIFY(FillLyric::TextTagger::init(root / "tagger", root / "tagger"));

    auto track = lyricTrack();
    track.singerInfo.setLanguages(
        {LanguageInfo(QStringLiteral("cmn"), QStringLiteral("Mandarin"), QStringLiteral("g2p")),
         LanguageInfo(QStringLiteral("yue"), QStringLiteral("Cantonese"), QStringLiteral("g2p"))});
    track.singerInfo.setConversionLanguages({QStringLiteral("cmn"), QStringLiteral("yue")});
    auto &clipDraft = track.clips.first();
    for (auto &note : clipDraft.notes)
        note.language = noteLanguage;
    clipDraft.notes.first().pronunciation.edited = QStringLiteral("old-reading");
    clipDraft.notes.first().pronunciationCandidates = {QStringLiteral("old-candidate")};

    RegistryFixture fixture;
    QVERIFY(fixture.runtime.project().insertTrack(commandContext(fixture.runtime), 0, track));
    const auto project =
        fixture.runtime.project().getProject(fixture.runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first();
    const auto before = fixture.runtime.documentVersion();
    const auto originalNotes = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(originalNotes);
    QCOMPARE(originalNotes.get().first().data.pronunciation.edited, QStringLiteral("old-reading"));
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("clip_id"), clip.id.value());
    arguments.insert(QStringLiteral("note_ids"),
                     QJsonArray{originalNotes.get().first().id.value()});
    arguments.insert(QStringLiteral("text"), QStringLiteral("你"));
    QJsonObject options;
    if (!splitter.isEmpty())
        options.insert(QStringLiteral("splitter_id"), splitter);
    if (!languageMode.isEmpty()) {
        QJsonObject language{
            {QStringLiteral("mode"), languageMode}
        };
        if (languageMode == QStringLiteral("explicit"))
            language.insert(QStringLiteral("language_id"), QStringLiteral("cmn"));
        options.insert(QStringLiteral("language"), language);
    }
    if (!options.isEmpty())
        arguments.insert(QStringLiteral("options"), options);
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto result = registry.invoke(QStringLiteral("notes.fill_lyrics"), arguments);
    QVERIFY2(result, qPrintable(errorMessage(result)));
    const auto notes = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(notes);
    QCOMPARE(notes.get().first().data.lyric, QStringLiteral("你"));
    QCOMPARE(notes.get().first().data.language, expectedLanguage);
    QVERIFY(notes.get().first().data.pronunciation.edited.isEmpty());
    QVERIFY(!notes.get().first().data.pronunciationCandidates.contains(
        QStringLiteral("old-candidate")));
    QCOMPARE(notes.get().at(1).data.lyric, originalNotes.get().at(1).data.lyric);
}

void AutomationProtocolTests::fillLyricsDerivesLanguageFromSlurFreeNotes() {
    // A skipped slur note keeps its own declaration, so it must not decide the
    // language of the notes that are actually filled.
    const auto configs = QFINDTESTDATA("../../app/Modules/FillLyric/configs");
    QVERIFY(!configs.isEmpty());
    const auto root = std::filesystem::path(configs.toStdU16String());
    QVERIFY(FillLyric::TextSplitter::init(root / "splitter"));
    QVERIFY(FillLyric::TextTagger::init(root / "tagger", root / "tagger"));

    auto track = lyricTrack();
    track.singerInfo.setLanguages(
        {LanguageInfo(QStringLiteral("cmn"), QStringLiteral("Mandarin"), QStringLiteral("g2p")),
         LanguageInfo(QStringLiteral("yue"), QStringLiteral("Cantonese"), QStringLiteral("g2p"))});
    track.singerInfo.setConversionLanguages({QStringLiteral("cmn"), QStringLiteral("yue")});
    // Cantonese is the singer default, so a mixed vote would fall through to
    // detection and hand the filled note yue instead of the surviving cmn.
    track.singerInfo.setDefaultLanguage(QStringLiteral("yue"));
    auto &clipDraft = track.clips.first();
    clipDraft.notes[0].language = QStringLiteral("cmn");
    clipDraft.notes[1].language = QStringLiteral("yue");

    RegistryFixture fixture;
    QVERIFY(fixture.runtime.project().insertTrack(commandContext(fixture.runtime), 0, track));
    const auto project =
        fixture.runtime.project().getProject(fixture.runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first();
    const auto before = fixture.runtime.documentVersion();
    const auto originalNotes = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(originalNotes);
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("clip_id"), clip.id.value());
    arguments.insert(QStringLiteral("note_ids"),
                     QJsonArray{originalNotes.get().at(0).id.value(),
                                originalNotes.get().at(1).id.value()});
    arguments.insert(QStringLiteral("text"), QStringLiteral("你"));
    arguments.insert(QStringLiteral("options"),
                     QJsonObject{{QStringLiteral("skip_slur"), true}});
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto result = registry.invoke(QStringLiteral("notes.fill_lyrics"), arguments);
    QVERIFY2(result, qPrintable(errorMessage(result)));
    const auto notes = fixture.runtime.notes().getNotes(before.documentId, clip.id);
    QVERIFY(notes);
    QCOMPARE(notes.get().at(0).data.lyric, QStringLiteral("你"));
    QCOMPARE(notes.get().at(0).data.language, QStringLiteral("cmn"));
    QCOMPARE(notes.get().at(1).data.lyric, QStringLiteral("-"));
    QCOMPARE(notes.get().at(1).data.language, QStringLiteral("yue"));
}

void AutomationProtocolTests::fillLyricsUnavailableLanguage() {
    RegistryFixture fixture;
    QVERIFY(
        fixture.runtime.project().insertTrack(commandContext(fixture.runtime), 0, lyricTrack()));
    const auto project =
        fixture.runtime.project().getProject(fixture.runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first();
    const auto originalNotes =
        fixture.runtime.notes().getNotes(project.get().document.documentId, clip.id);
    QVERIFY(originalNotes);
    const auto before = fixture.runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("clip_id"), clip.id.value());
    arguments.insert(QStringLiteral("note_ids"),
                     QJsonArray{originalNotes.get().first().id.value()});
    arguments.insert(QStringLiteral("text"), QStringLiteral("你好"));
    arguments.insert(QStringLiteral("options"), QJsonObject{
        {QStringLiteral("language"), QJsonObject{
            {QStringLiteral("mode"), QStringLiteral("explicit")},
            {QStringLiteral("language_id"), QStringLiteral("jpn")}}}});
    PublicAutomationRegistry registry(fixture.runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto result = registry.invoke(QStringLiteral("notes.fill_lyrics"), arguments);
    QVERIFY(!result);
    QCOMPARE(result.getError().code, AutomationErrorCode::InvalidArgument);
    QCOMPARE(result.getError().fieldPath, QStringLiteral("/options/language/language_id"));
    QCOMPARE(fixture.runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::publicClipCopyAndMovePreserveTheSourcePhrase() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    auto harmony = lyricTrack();
    harmony.name = QStringLiteral("Harmony");
    harmony.clips.clear();
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 1, harmony));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto sourceClip = project.get().tracks.first().clips.first().id;
    const auto sourceTrack = project.get().tracks.first().id;
    const auto destinationTrack = project.get().tracks.at(1).id;
    const auto sourceNotes =
        runtime.notes().getNotes(runtime.documentVersion().documentId, sourceClip);
    QVERIFY(sourceNotes);
    const auto original = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto originalSourceTrack =
        original.value("content").toObject().value("tracks").toArray().at(0);
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    auto copyArguments = commandArguments(runtime.documentVersion());
    copyArguments.insert(QStringLiteral("clip_ids"), QJsonArray{sourceClip.value()});
    copyArguments.insert(QStringLiteral("destination"),
                         QJsonObject{{"target_track_id", sourceTrack.value()}, {"start", 3840}});
    const auto copied = registry.invoke(QStringLiteral("clips.duplicate"), copyArguments);
    QVERIFY2(copied, qPrintable(errorMessage(copied)));
    int copiedId = -1;
    for (const auto &value : copied.get().value(QStringLiteral("created_objects")).toArray()) {
        const auto object = value.toObject().value(QStringLiteral("object")).toObject();
        if (object.value(QStringLiteral("kind")).toString() == QStringLiteral("clip"))
            copiedId = object.value(QStringLiteral("id")).toInt(-1);
    }
    QVERIFY(copiedId >= 0 && copiedId != sourceClip.value());
    const auto copiedNotes =
        runtime.notes().getNotes(runtime.documentVersion().documentId, ClipId(copiedId));
    QVERIFY(copiedNotes);
    QCOMPARE(copiedNotes.get().size(), sourceNotes.get().size());
    for (qsizetype index = 0; index < sourceNotes.get().size(); ++index) {
        const auto &copy = copiedNotes.get().at(index);
        const auto &source = sourceNotes.get().at(index);
        QVERIFY(copy.id != source.id);
        QCOMPARE(copy.data.localStart, source.data.localStart);
        QCOMPARE(copy.data.keyIndex, source.data.keyIndex);
        QCOMPARE(copy.data.lyric, source.data.lyric);
    }
    auto moveArguments = commandArguments(runtime.documentVersion());
    moveArguments.insert(QStringLiteral("moves"),
                         QJsonArray{
                             QJsonObject{{"clip_id", copiedId},
                                         {"target_track_id", destinationTrack.value()},
                                         {"start", 960}}
    });
    const auto moved = registry.invoke(QStringLiteral("clips.move"), moveArguments);
    QVERIFY2(moved, qPrintable(errorMessage(moved)));
    const auto afterMove = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(afterMove);
    const auto &originalTrack = afterMove.get().tracks.first();
    const auto &targetTrack = afterMove.get().tracks.at(1);
    QCOMPARE(originalTrack.clips.size(), 1);
    QCOMPARE(originalTrack.clips.first().id, sourceClip);
    QCOMPARE(originalTrack.clips.first().data.properties.start, 0);
    QCOMPARE(targetTrack.id, destinationTrack);
    QCOMPARE(targetTrack.clips.size(), 1);
    QCOMPARE(targetTrack.clips.first().id, ClipId(copiedId));
    QCOMPARE(targetTrack.clips.first().data.properties.start, 960);
    auto leftArguments = commandArguments(runtime.documentVersion());
    leftArguments.insert(QStringLiteral("clip_id"), copiedId);
    leftArguments.insert(QStringLiteral("start"), 1200);
    const auto left = registry.invoke(QStringLiteral("clips.resize_left"), leftArguments);
    QVERIFY2(left, qPrintable(errorMessage(left)));
    auto rightArguments = commandArguments(runtime.documentVersion());
    rightArguments.insert(QStringLiteral("clip_id"), copiedId);
    rightArguments.insert(QStringLiteral("end"), 2880);
    const auto right = registry.invoke(QStringLiteral("clips.resize_right"), rightArguments);
    QVERIFY2(right, qPrintable(errorMessage(right)));
    const auto trimmed = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(trimmed);
    const auto &trimmedProperties = trimmed.get().tracks.at(1).clips.first().data.properties;
    QCOMPARE(trimmedProperties.start + trimmedProperties.clipStart, 1200);
    QCOMPARE(trimmedProperties.start + trimmedProperties.clipStart + trimmedProperties.clipLen,
             2880);
    const auto trimmedNotes =
        runtime.notes().getNotes(runtime.documentVersion().documentId, ClipId(copiedId));
    QVERIFY(trimmedNotes);
    QCOMPARE(trimmedNotes.get().size(), copiedNotes.get().size());
    for (qsizetype index = 0; index < copiedNotes.get().size(); ++index) {
        const auto &before = copiedNotes.get().at(index);
        const auto &after = trimmedNotes.get().at(index);
        QCOMPARE(after.id, before.id);
        QCOMPARE(after.data.localStart, before.data.localStart);
        QCOMPARE(after.data.length, before.data.length);
        QCOMPARE(after.data.keyIndex, before.data.keyIndex);
        QCOMPARE(after.data.lyric, before.data.lyric);
    }
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model())
                 .value("content")
                 .toObject()
                 .value("tracks")
                 .toArray()
                 .at(0),
             originalSourceTrack);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), original);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::publicNotePhraseEditsPreserveUnselectedNotesAndHistory() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto draft = lyricTrack();
    draft.clips.first().notes[0].length = 317;
    draft.clips.first().notes[1].length = 317;
    draft.clips.first().notes[0].pronunciation.original = QStringLiteral("automatic");
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, draft));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clipId = project.get().tracks.first().clips.first().id;
    const auto originalNotes =
        runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(originalNotes);
    QCOMPARE(originalNotes.get().size(), 4);
    const auto firstId = originalNotes.get().at(0).id;
    const auto secondId = originalNotes.get().at(1).id;
    const QJsonArray selected{firstId.value(), secondId.value()};
    const auto *initialUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    QList<QJsonObject> checkpoints{TestSupport::projectSnapshot(fixture.runtimeFixture.model())};
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    QJsonObject lastMutation;
    const auto apply = [&](const QString &tool, QJsonObject arguments) -> QString {
        const auto before = runtime.documentVersion();
        const auto command = commandArguments(before);
        for (auto it = command.begin(); it != command.end(); ++it)
            arguments.insert(it.key(), it.value());
        const auto result = registry.invoke(tool, arguments);
        if (!result)
            return errorMessage(result);
        lastMutation = result.get();
        if (!lastMutation.value(QStringLiteral("changed")).toBool() ||
            runtime.documentVersion().documentId != before.documentId ||
            runtime.documentVersion().revision != before.revision + 1)
            return tool + QStringLiteral(" did not commit exactly one document revision");
        checkpoints.append(TestSupport::projectSnapshot(fixture.runtimeFixture.model()));
        return {};
    };
    const auto noteArguments = [&](const QJsonArray &ids) {
        return QJsonObject{
            {QStringLiteral("clip_id"),  clipId.value()},
            {QStringLiteral("note_ids"), ids           }
        };
    };

    auto arguments = noteArguments(selected);
    arguments.insert(QStringLiteral("delta_tick"), 73);
    arguments.insert(QStringLiteral("delta_key"), 2);
    QCOMPARE(apply(QStringLiteral("notes.move"), arguments), QString{});
    const auto moved = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(moved);
    QCOMPARE(moved.get().at(0).data.localStart, 73);
    QCOMPARE(moved.get().at(1).data.localStart, 553);
    QCOMPARE(moved.get().at(0).data.keyIndex, 62);
    QCOMPARE(moved.get().at(1).data.keyIndex, 62);

    arguments = noteArguments(selected);
    arguments.insert(QStringLiteral("quantize"), 16);
    arguments.insert(QStringLiteral("quantize_start"), true);
    arguments.insert(QStringLiteral("quantize_length"), true);
    QCOMPARE(apply(QStringLiteral("notes.quantize"), arguments), QString{});
    const auto quantized = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(quantized);
    QCOMPARE(quantized.get().at(0).data.localStart, 120);
    QCOMPARE(quantized.get().at(1).data.localStart, 600);
    QCOMPARE(quantized.get().at(0).data.length, 360);
    QCOMPARE(quantized.get().at(1).data.length, 360);

    arguments = noteArguments(QJsonArray{firstId.value()});
    arguments.insert(QStringLiteral("delta_tick"), 60);
    QCOMPARE(apply(QStringLiteral("notes.resize_left"), arguments), QString{});
    const auto leftTrimmed = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(leftTrimmed);
    QCOMPARE(leftTrimmed.get().first().data.localStart, 180);
    QCOMPARE(leftTrimmed.get().first().data.length, 300);
    arguments.insert(QStringLiteral("delta_tick"), 120);
    QCOMPARE(apply(QStringLiteral("notes.resize_right"), arguments), QString{});
    const auto rightTrimmed =
        runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(rightTrimmed);
    QCOMPARE(rightTrimmed.get().first().data.localStart, 180);
    QCOMPARE(rightTrimmed.get().first().data.length, 420);

    QCOMPARE(apply(QStringLiteral("notes.split_at"),
                   {
                       {QStringLiteral("clip_id"),        clipId.value() },
                       {QStringLiteral("note_id"),        firstId.value()},
                       {QStringLiteral("local_position"), 420            }
    }),
             QString{});
    const auto created = lastMutation.value(QStringLiteral("created_objects")).toArray();
    QCOMPARE(created.size(), 1);
    const auto createdObject =
        created.first().toObject().value(QStringLiteral("object")).toObject();
    QCOMPARE(createdObject.value(QStringLiteral("kind")).toString(), QStringLiteral("note"));
    const NoteId splitId(createdObject.value(QStringLiteral("id")).toInt(-1));
    QVERIFY(splitId.value() >= 0 && splitId != firstId && splitId != secondId);
    const auto split = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(split);
    QCOMPARE(split.get().size(), 5);
    QCOMPARE(split.get().at(0).id, firstId);
    QCOMPARE(split.get().at(0).data.localStart, 180);
    QCOMPARE(split.get().at(0).data.length, 240);
    QCOMPARE(split.get().at(1).id, splitId);
    QCOMPARE(split.get().at(1).data.localStart, 420);
    QCOMPARE(split.get().at(1).data.length, 180);
    QCOMPARE(split.get().at(1).data.keyIndex, 62);
    QCOMPARE(split.get().at(1).data.lyric, QStringLiteral("-"));

    QCOMPARE(apply(QStringLiteral("notes.set_lyric"),
                   {
                       {QStringLiteral("clip_id"), clipId.value()              },
                       {QStringLiteral("note_id"), firstId.value()             },
                       {QStringLiteral("lyric"),   QStringLiteral("new phrase")}
    }),
             QString{});
    const auto beforeCopy = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(beforeCopy);
    QCOMPARE(beforeCopy.get().first().data.lyric, QStringLiteral("new phrase"));
    const auto &unchangedSecond = beforeCopy.get().at(2);
    QCOMPARE(unchangedSecond.id, secondId);
    QCOMPARE(unchangedSecond.data.localStart, 600);
    QCOMPARE(unchangedSecond.data.length, 360);
    for (qsizetype index = 2; index < originalNotes.get().size(); ++index) {
        const auto &original = originalNotes.get().at(index);
        const auto &retained = beforeCopy.get().at(index + 1);
        QCOMPARE(retained.id, original.id);
        QCOMPARE(retained.data.localStart, original.data.localStart);
        QCOMPARE(retained.data.length, original.data.length);
        QCOMPARE(retained.data.keyIndex, original.data.keyIndex);
        QCOMPARE(retained.data.lyric, original.data.lyric);
        QCOMPARE(retained.data.language, original.data.language);
    }

    QCOMPARE(apply(QStringLiteral("notes.set_pronunciation"),
                   {
                       {QStringLiteral("clip_id"),       clipId.value()          },
                       {QStringLiteral("note_id"),       firstId.value()         },
                       {QStringLiteral("source"),        QStringLiteral("edited")},
                       {QStringLiteral("pronunciation"), QStringLiteral("custom")}
    }),
             QString{});
    const auto pronounced = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(pronounced);
    QCOMPARE(pronounced.get().first().data.pronunciation.original, QStringLiteral("automatic"));
    QCOMPARE(pronounced.get().first().data.pronunciation.edited, QStringLiteral("custom"));
    QCOMPARE(apply(QStringLiteral("notes.reset_pronunciation"),
                   {
                       {QStringLiteral("clip_id"), clipId.value() },
                       {QStringLiteral("note_id"), firstId.value()}
    }),
             QString{});
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()),
             checkpoints.at(checkpoints.size() - 3));

    QCOMPARE(apply(QStringLiteral("notes.duplicate"),
                   {
                       {QStringLiteral("source_clip_id"), clipId.value()                              },
                       {QStringLiteral("note_ids"),       QJsonArray{firstId.value(), splitId.value()}},
                       {QStringLiteral("target_clip_id"), clipId.value()                              },
                       {QStringLiteral("target_start"),   2160                                        }
    }),
             QString{});
    const auto copies = lastMutation.value(QStringLiteral("created_objects")).toArray();
    QCOMPARE(copies.size(), 2);
    const auto afterCopy = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(afterCopy);
    QCOMPARE(afterCopy.get().size(), beforeCopy.get().size() + 2);
    QJsonArray copiedIds;
    for (qsizetype index = 0; index < copies.size(); ++index) {
        const auto object = copies.at(index).toObject().value(QStringLiteral("object")).toObject();
        QCOMPARE(object.value(QStringLiteral("kind")).toString(), QStringLiteral("note"));
        const NoteId copyId(object.value(QStringLiteral("id")).toInt(-1));
        QVERIFY(copyId.value() >= 0 && copyId != firstId && copyId != splitId);
        copiedIds.append(copyId.value());
        const auto &copy = afterCopy.get().at(beforeCopy.get().size() + index);
        const auto &source = beforeCopy.get().at(index);
        QCOMPARE(copy.id, copyId);
        QCOMPARE(copy.data.localStart,
                 source.data.localStart + 2160 - beforeCopy.get().first().data.localStart);
        QCOMPARE(copy.data.length, source.data.length);
        QCOMPARE(copy.data.keyIndex, source.data.keyIndex);
        QCOMPARE(copy.data.lyric, source.data.lyric);
        QCOMPARE(copy.data.language, source.data.language);
    }
    QCOMPARE(apply(QStringLiteral("notes.remove"), noteArguments(copiedIds)), QString{});
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()),
             checkpoints.at(checkpoints.size() - 3));

    fixture.verifyHistorySnapshots(registry, checkpoints, initialUndo);
}

void AutomationProtocolTests::publicTimelineEditsPreserveThePhraseAndUndo() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto draft = lyricTrack();
    draft.clips.first().notes.last().localStart = 2400;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, draft));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clipId = project.get().tracks.first().clips.first().id;
    const auto originalNotes =
        runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(originalNotes);
    const auto original = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto originalTracks =
        original.value(QStringLiteral("content")).toObject().value(QStringLiteral("tracks"));
    const auto *initialUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto query = [&] {
        return registry.invoke(
            QStringLiteral("timeline.get"),
            {
                {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()}
        });
    };
    const auto initial = query();
    QVERIFY2(initial, qPrintable(errorMessage(initial)));
    const auto initialTimeline = initial.get().value(QStringLiteral("snapshot")).toObject();
    QList<QJsonObject> checkpoints{original};
    const auto apply = [&](const QString &tool, QJsonObject arguments) -> QString {
        const auto before = runtime.documentVersion();
        const auto context = commandArguments(before);
        for (auto it = context.begin(); it != context.end(); ++it)
            arguments.insert(it.key(), it.value());
        const auto result = registry.invoke(tool, arguments);
        if (!result)
            return errorMessage(result);
        if (!result.get().value(QStringLiteral("changed")).toBool() ||
            runtime.documentVersion().documentId != before.documentId ||
            runtime.documentVersion().revision != before.revision + 1)
            return tool + QStringLiteral(" did not commit exactly one document revision");
        const auto snapshot = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
        if (snapshot.value(QStringLiteral("content")).toObject().value(QStringLiteral("tracks")) !=
            originalTracks)
            return tool + QStringLiteral(" changed phrase content");
        checkpoints.append(snapshot);
        return {};
    };

    QCOMPARE(apply(QStringLiteral("tempos.set"),
                   {
                       {QStringLiteral("tick"),  1920 },
                       {QStringLiteral("tempo"), 93.75}
    }),
             QString{});
    QCOMPARE(apply(QStringLiteral("time_signatures.set"),
                   {
                       {QStringLiteral("bar_index"),   1},
                       {QStringLiteral("numerator"),   3},
                       {QStringLiteral("denominator"), 4}
    }),
             QString{});
    const auto changed = query();
    QVERIFY2(changed, qPrintable(errorMessage(changed)));
    const auto changedTimeline = changed.get().value(QStringLiteral("snapshot")).toObject();
    auto expectedTempos = initialTimeline.value(QStringLiteral("tempos")).toArray();
    expectedTempos.append(QJsonObject{
        {QStringLiteral("tick"),  1920 },
        {QStringLiteral("tempo"), 93.75}
    });
    auto expectedSignatures = initialTimeline.value(QStringLiteral("time_signatures")).toArray();
    expectedSignatures.append(QJsonObject{
        {QStringLiteral("bar_index"),   1},
        {QStringLiteral("numerator"),   3},
        {QStringLiteral("denominator"), 4}
    });
    QCOMPARE(changedTimeline.value(QStringLiteral("tempos")).toArray(), expectedTempos);
    QCOMPARE(changedTimeline.value(QStringLiteral("time_signatures")).toArray(),
             expectedSignatures);

    QCOMPARE(apply(QStringLiteral("tempos.remove"),
                   {
                       {QStringLiteral("tick"), 1920}
    }),
             QString{});
    const auto withoutTempo = query();
    QVERIFY(withoutTempo);
    const auto remaining = withoutTempo.get().value(QStringLiteral("snapshot")).toObject();
    QCOMPARE(remaining.value(QStringLiteral("tempos")),
             initialTimeline.value(QStringLiteral("tempos")));
    QCOMPARE(remaining.value(QStringLiteral("time_signatures")).toArray(), expectedSignatures);
    QCOMPARE(apply(QStringLiteral("time_signatures.remove"),
                   {
                       {QStringLiteral("bar_index"), 1}
    }),
             QString{});
    const auto restored = query();
    QVERIFY(restored);
    QCOMPARE(restored.get().value(QStringLiteral("snapshot")).toObject(), initialTimeline);
    const auto masterArguments = [&] {
        return QJsonObject{
            {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()}
        };
    };
    const auto originalMaster = registry.invoke(QStringLiteral("master.get"), masterArguments());
    QVERIFY(originalMaster);
    QCOMPARE(apply(QStringLiteral("master.set_mute"),
                   {
                       {QStringLiteral("mute"), true}
    }),
             QString{});
    QCOMPARE(apply(QStringLiteral("master.set_solo"),
                   {
                       {QStringLiteral("solo"), true}
    }),
             QString{});
    const auto mutedSolo = registry.invoke(QStringLiteral("master.get"), masterArguments());
    QVERIFY(mutedSolo);
    auto expectedMaster = originalMaster.get().value(QStringLiteral("snapshot")).toObject();
    expectedMaster.insert(QStringLiteral("mute"), true);
    expectedMaster.insert(QStringLiteral("solo"), true);
    QCOMPARE(mutedSolo.get().value(QStringLiteral("snapshot")).toObject(), expectedMaster);
    const auto retained = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(retained);
    QCOMPARE(retained.get().size(), originalNotes.get().size());
    for (qsizetype index = 0; index < originalNotes.get().size(); ++index)
        QCOMPARE(retained.get().at(index).id, originalNotes.get().at(index).id);

    fixture.verifyHistorySnapshots(registry, checkpoints, initialUndo);
}

void AutomationProtocolTests::independentDocumentEditsShareABase() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto document = DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {lyricTrack(), lyricTrack()};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(runtime), document));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto first = project.get().tracks.first().id;
    const auto second = project.get().tracks.last().id;
    auto name = commandArguments(base);
    name.insert("track_id", first.value());
    name.insert("name", "Solo");
    const auto renamed = registry.invoke("tracks.rename", name);
    QVERIFY2(renamed, qPrintable(errorMessage(renamed)));
    const auto afterRename = runtime.documentVersion();
    auto pan = commandArguments(base);
    pan.insert("track_id", first.value());
    pan.insert("pan", 0.25);
    const auto panned =
        registry.invoke("tracks.set_pan", pan, {.source = InvocationSource::PublicJsonRpc});
    QVERIFY2(panned, qPrintable(errorMessage(panned)));
    QCOMPARE(panned.get().value("previous").toObject().value("revision").toInteger(),
             static_cast<qint64>(afterRename.revision));
    name.insert("track_id", second.value());
    name.insert("name", "Harmony");
    QVERIFY(registry.invoke("tracks.rename", name));
    const auto beforeConflict = runtime.documentVersion();
    const auto *lastEdit = fixture.runtimeFixture.history()->nextUndoEntry();
    name.insert("track_id", first.value());
    const auto rejected = registry.invoke("tracks.rename", name);
    QVERIFY(!rejected);
    const auto &error = rejected.getError();
    QCOMPARE(error.code, AutomationErrorCode::RevisionConflict);
    QCOMPARE(error.reason, QStringLiteral("target_changed"));
    QVERIFY(error.baseRevision && error.actualRevision && error.changedAt);
    QCOMPARE(error.baseRevision.value(), base.revision);
    QCOMPARE(error.actualRevision.value(), beforeConflict.revision);
    QCOMPARE(error.changedAt.value(), afterRename.revision);
    QCOMPARE(error.fieldPath, QStringLiteral("name"));
    QVERIFY(error.object && error.object->kind == ObjectKind::Track);
    QCOMPARE(error.object->value, first.value());

    auto future = commandArguments({base.documentId, beforeConflict.revision + 1});
    future.insert("track_id", second.value());
    future.insert("gain", 0.5);
    const auto ahead = registry.invoke("tracks.set_gain", future);
    QVERIFY(!ahead);
    QCOMPARE(ahead.getError().reason, QStringLiteral("future_revision"));
    QCOMPARE(runtime.documentVersion(), beforeConflict);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), lastEdit);
    const auto edited = runtime.project().getProject(base.documentId);
    QVERIFY(edited);
    QCOMPARE(edited.get().tracks.first().data.name, QStringLiteral("Solo"));
    QCOMPARE(edited.get().tracks.first().data.pan, 0.25);
    QCOMPARE(edited.get().tracks.last().data.name, QStringLiteral("Harmony"));
    QVERIFY(registry.invoke("history.undo", commandArguments(beforeConflict)));
    auto stale = commandArguments(beforeConflict);
    stale.insert("track_id", first.value());
    stale.insert("pan", 0.75);
    const auto afterUndo = registry.invoke("tracks.set_pan", stale);
    QVERIFY(!afterUndo);
    QCOMPARE(afterUndo.getError().code, AutomationErrorCode::RevisionConflict);
    const auto undone = runtime.project().getProject(base.documentId);
    QVERIFY(undone);
    QCOMPARE(undone.get().tracks.last().data.name, QStringLiteral("Lead"));
    QCOMPARE(undone.get().tracks.first().data.pan, 0.25);
}

void AutomationProtocolTests::closingADocumentRespectsUncommittedEdits() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    const auto base = runtime.documentVersion();
    bool closing = false;
    PublicAutomationHostServices host;
    host.closeDocument = [&](CoreRuntime &, bool) -> AutomationResult<DocumentVersion> {
        closing = true;
        return DocumentVersion{};
    };
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard, fixture.admission,
                                      std::move(host));
    auto close = commandArguments(base);
    close.insert("discard_changes", true);
    runtime.dispatcher().setEditConflictCheck([](const RevisionScope &) { return true; });
    const auto blocked = registry.invoke("documents.close", close);
    QVERIFY(!blocked);
    QCOMPARE(blocked.getError().code, AutomationErrorCode::Busy);
    QCOMPARE(blocked.getError().reason, QStringLiteral("edit_gesture"));
    QVERIFY(!closing);
    QCOMPARE(runtime.documentVersion(), base);
    runtime.dispatcher().setEditConflictCheck({});
    QVERIFY(registry.invoke("documents.close", close));
    QVERIFY(closing);
}

void AutomationProtocolTests::publicReadsRejectPartialCommits() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto id = project.get().tracks.first().id;
    const QJsonObject query{
        {"document_id", base.documentId.toString()},
        {"track_id",    id.value()                }
    };
    std::optional<AutomationError> blocked;
    auto *history = fixture.runtimeFixture.history();
    const auto subscription = connect(history, &HistoryManager::undoRedoChanged, this, [&] {
        const auto read = registry.invoke("tracks.get", query);
        if (!read)
            blocked = read.getError();
    });
    const auto cleanup = qScopeGuard([&] { disconnect(subscription); });
    QVERIFY(runtime.project().renameTrack(commandContext(runtime), id, "Published"));
    QVERIFY(blocked);
    QCOMPARE(blocked->code, AutomationErrorCode::Busy);
    QCOMPARE(blocked->reason, QStringLiteral("committing"));
    const auto read = registry.invoke("tracks.get", query);
    QVERIFY2(read, qPrintable(errorMessage(read)));
    QCOMPARE(read.get().value("document").toObject().value("revision").toInteger(-1),
             static_cast<qint64>(runtime.documentVersion().revision));
    QCOMPARE(read.get().value("snapshot").toObject().value("name").toString(),
             QStringLiteral("Published"));
}

void AutomationProtocolTests::wordEditsProtectManualPronunciationAndHistory() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto document = DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {lyricTrack(), lyricTrack()};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(runtime), document));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto first = project.get().tracks.first().clips.first().id;
    const auto second = project.get().tracks.last().clips.first().id;
    const auto original = runtime.notes().getNotes(base.documentId, first);
    QVERIFY(original && !original.get().isEmpty());
    const auto id = original.get().first().id;
    QVERIFY(runtime.notes().setPronunciation(commandContext(runtime), first, id, false, "manual"));
    auto insert = commandArguments(base);
    insert.insert("clip_id", second.value());
    insert.insert("idempotency_key", "append-phrase");
    insert.insert(
        "notes",
        QJsonArray{
            QJsonObject{
                        {"local_start", 2400}, {"length", 240}, {"key_index", 62}, {"lyric", "new"}}
    });
    const auto added = registry.invoke("notes.insert", insert);
    QVERIFY2(added, qPrintable(errorMessage(added)));
    const auto after = runtime.documentVersion();
    const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
    const auto replay = registry.invoke("notes.insert", insert);
    QVERIFY(replay);
    QCOMPARE(replay.get(), added.get());
    insert.insert("base_revision", static_cast<qint64>(after.revision));
    const auto changedKey = registry.invoke("notes.insert", insert);
    QVERIFY(!changedKey);
    QCOMPARE(changedKey.getError().code, AutomationErrorCode::IdempotencyConflict);
    auto lyric = commandArguments(base);
    lyric.insert("clip_id", first.value());
    lyric.insert("note_id", id.value());
    lyric.insert("lyric", "changed");
    const auto conflict = registry.invoke("notes.set_lyric", lyric);
    QVERIFY(!conflict);
    QCOMPARE(conflict.getError().code, AutomationErrorCode::RevisionConflict);
    const auto preserved = runtime.notes().getNotes(base.documentId, first);
    QVERIFY(preserved);
    QCOMPARE(preserved.get().first().data.pronunciation.edited, QStringLiteral("manual"));
    QCOMPARE(runtime.documentVersion(), after);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
}

void AutomationProtocolTests::parameterEditsProtectTheirLayerAndClipGeometry() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto clipId = project.get().tracks.first().clips.first().id;
    auto draw = commandArguments(base);
    draw.insert("clip_id", clipId.value());
    draw.insert("local_start", 0);
    draw.insert("step", 5);
    draw.insert("values", QJsonArray{10, 20, 30});
    draw.insert("name", "gender");
    const auto first = registry.invoke("parameters.draw", draw);
    QVERIFY2(first, qPrintable(errorMessage(first)));
    draw.insert("name", "energy");
    draw.insert("values", QJsonArray{-12000, -9000, -6000});
    const auto second = registry.invoke("parameters.draw", draw);
    QVERIFY2(second, qPrintable(errorMessage(second)));
    draw.insert("values", QJsonArray{-6000, -9000, -12000});
    const auto overlapping = registry.invoke("parameters.draw", draw);
    QVERIFY(!overlapping);
    QCOMPARE(overlapping.getError().code, AutomationErrorCode::RevisionConflict);
    const auto after = runtime.documentVersion();
    auto insert = commandArguments(after);
    insert.insert("clip_id", clipId.value());
    insert.insert("notes",
                  QJsonArray{
                      QJsonObject{{"local_start", 4800}, {"length", 240}, {"key_index", 60}}
    });
    QVERIFY(registry.invoke("notes.insert", insert));
    draw.insert("base_revision", static_cast<qint64>(after.revision));
    const auto extended = registry.invoke("parameters.draw", draw);
    QVERIFY(!extended);
    QCOMPARE(extended.getError().fieldPath, QStringLiteral("geometry"));
}

void AutomationProtocolTests::batchLyricsAreAtomicAndSupportTargetedReadback() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    const auto all = runtime.notes().getNotes(base.documentId, clip);
    QVERIFY(all && all.get().size() >= 3);
    const int first = all.get().first().id.value();
    const int last = all.get().last().id.value();
    const auto before = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
    auto patch = commandArguments(base);
    patch.insert("clip_id", clip.value());
    const QJsonObject left{
        {"note_id", first  },
        {"lyric",   "new-a"}
    };
    const QJsonObject right{
        {"note_id", last   },
        {"lyric",   "new-b"}
    };
    fixture.access.update(AutomationWire::ControlLevel::Custom, {"notes.patch_lyrics"});
    patch.insert("edits", QJsonArray{left, right});
    const auto denied = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY(!denied);
    QCOMPARE(denied.getError().code, AutomationErrorCode::PermissionDenied);
    fixture.access.update(AutomationWire::ControlLevel::L1);
    patch.insert("edits", QJsonArray{left, left});
    const auto duplicate = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY(!duplicate);
    QCOMPARE(duplicate.getError().code, AutomationErrorCode::InvalidArgument);
    patch.insert("edits", QJsonArray{
                              left, QJsonObject{{"note_id", 2147483647}, {"lyric", "x"}}
    });
    const auto missing = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY(!missing);
    QCOMPARE(missing.getError().code, AutomationErrorCode::NotFound);
    QCOMPARE(runtime.documentVersion(), base);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), before);

    patch.insert("edits", QJsonArray{right, left});
    const auto applied = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY2(applied, qPrintable(errorMessage(applied)));
    const auto committed = runtime.documentVersion();
    QCOMPARE(committed.revision, base.revision + 1);
    const auto stale = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY(!stale);
    QCOMPARE(stale.getError().code, AutomationErrorCode::RevisionConflict);
    const QJsonObject query{
        {"document_id", base.documentId.toString()},
        {"clip_id",     clip.value()              },
        {"note_ids",    QJsonArray{last, first}   }
    };
    const auto readback = registry.invoke("notes.list", query);
    QVERIFY2(readback, qPrintable(errorMessage(readback)));
    const auto results = readback.get().value("notes").toArray();
    QCOMPARE(results.size(), 2);
    QCOMPARE(results.first().toObject().value("note_id").toInt(), first);
    QCOMPARE(results.first().toObject().value("lyric").toString(), QStringLiteral("new-a"));
    QCOMPARE(results.last().toObject().value("lyric").toString(), QStringLiteral("new-b"));
    patch.insert("base_revision", static_cast<qint64>(committed.revision));
    const auto unchanged = registry.invoke("notes.patch_lyrics", patch);
    QVERIFY(unchanged && !unchanged.get().value("changed").toBool());
    QCOMPARE(runtime.documentVersion(), committed);
    QVERIFY(registry.invoke("history.undo", commandArguments(committed)));
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), before);
}

void AutomationProtocolTests::collectionCursorsFollowTheQueryResult() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto draft = DocumentAutomationFacade::newDocumentDraft(false);
    draft.tracks = {lyricTrack(), lyricTrack()};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(runtime), draft));
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto base = runtime.documentVersion();
    const auto project = runtime.project().getProject(base.documentId);
    QVERIFY(project);
    const auto &track = project.get().tracks.first();
    const auto clipId = track.clips.first().id;
    const auto all = runtime.notes().getNotes(base.documentId, clipId);
    QVERIFY(all && all.get().size() >= 3);
    const auto first = all.get().first().id;
    const auto last = all.get().last().id;
    QJsonObject tracks{
        {"document_id", base.documentId.toString()},
        {"limit",       1                         }
    };
    auto clips = tracks;
    auto notes = tracks;
    notes.insert("clip_id", clipId.value());
    notes.insert("note_ids", QJsonArray{first.value(), last.value()});
    const auto startPage = [&](const QString &tool, QJsonObject &query) {
        const auto page = registry.invoke(tool, query);
        QVERIFY2(page, qPrintable(errorMessage(page)));
        const auto cursor = page.get().value("next_cursor").toString();
        QVERIFY(!cursor.isEmpty());
        query.insert("cursor", cursor);
    };
    startPage("tracks.list", tracks);
    startPage("clips.list", clips);
    startPage("notes.list", notes);
    QVERIFY(runtime.timeline().setTempo(commandContext(runtime), 960, 137));
    QVERIFY(registry.invoke("tracks.list", tracks));
    QVERIFY(registry.invoke("clips.list", clips));
    notes.insert("note_ids", QJsonArray{last.value(), first.value()});
    const auto page = registry.invoke("notes.list", notes);
    QVERIFY2(page, qPrintable(errorMessage(page)));
    QCOMPARE(page.get().value("notes").toArray().first().toObject().value("note_id").toInt(),
             last.value());
    QCOMPARE(page.get().value("document").toObject().value("revision").toInteger(),
             static_cast<qint64>(runtime.documentVersion().revision));

    QVERIFY(runtime.project().renameTrack(commandContext(runtime), track.id, "Changed"));
    QVERIFY(runtime.project().renameClip(commandContext(runtime), clipId, "Changed"));
    QVERIFY(runtime.notes().setLyric(commandContext(runtime), clipId, first, "Changed"));
    const auto rejectPage = [&](const QString &tool, const QJsonObject &query) {
        const auto stale = registry.invoke(tool, query);
        QVERIFY(!stale);
        QCOMPARE(stale.getError().fieldPath, QStringLiteral("cursor"));
    };
    rejectPage("tracks.list", tracks);
    rejectPage("clips.list", clips);
    rejectPage("notes.list", notes);
}

void AutomationProtocolTests::publicTrackOrganizationPreservesClipsAndHistory() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto lead = lyricTrack();
    auto harmony = lyricTrack();
    harmony.name = QStringLiteral("Harmony");
    harmony.clips.first().notes.first().keyIndex = 67;
    auto document = DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {lead, harmony};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(runtime), document));
    const auto initial = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(initial);
    const auto leadId = initial.get().tracks.first().id;
    const auto harmonyId = initial.get().tracks.last().id;
    const auto clipId = initial.get().tracks.first().clips.first().id;
    const auto notesBefore = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(notesBefore);
    const auto original = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto originalHarmony = original.value(QStringLiteral("content"))
                                     .toObject()
                                     .value(QStringLiteral("tracks"))
                                     .toArray()
                                     .last();
    const auto *initialUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    QList<QJsonObject> checkpoints{original};
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto apply = [&](const QString &tool, QJsonObject arguments) -> QString {
        const auto before = runtime.documentVersion();
        const auto context = commandArguments(before);
        for (auto it = context.begin(); it != context.end(); ++it)
            arguments.insert(it.key(), it.value());
        const auto result = registry.invoke(tool, arguments);
        if (!result)
            return errorMessage(result);
        if (!result.get().value(QStringLiteral("changed")).toBool() ||
            runtime.documentVersion().documentId != before.documentId ||
            runtime.documentVersion().revision != before.revision + 1)
            return tool + QStringLiteral(" did not commit exactly one document revision");
        checkpoints.append(TestSupport::projectSnapshot(fixture.runtimeFixture.model()));
        return {};
    };
    QCOMPARE(
        apply(QStringLiteral("tracks.insert"),
              {
                  {"index",  1                                                 },
                  {"tracks", QJsonArray{QJsonObject{{"client_ref", "scratch"}}}}
    }),
        QString{});
    const auto inserted = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(inserted);
    QCOMPARE(inserted.get().tracks.size(), 3);
    const auto scratchId = inserted.get().tracks.at(1).id;
    QVERIFY(scratchId.isValid() && scratchId != leadId && scratchId != harmonyId);
    QVERIFY(!inserted.get().tracks.at(1).data.name.isEmpty());
    QVERIFY(inserted.get().tracks.at(1).clips.isEmpty());
    QCOMPARE(inserted.get().tracks.first().id, leadId);
    QCOMPARE(inserted.get().tracks.last().id, harmonyId);
    QCOMPARE(apply(QStringLiteral("tracks.move"),
                   {
                       {"track_ids",    QJsonArray{harmonyId.value(), leadId.value()}},
                       {"target_index", 3                                            }
    }),
             QString{});
    const auto moved = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(moved);
    QCOMPARE(moved.get().tracks.at(0).id, scratchId);
    QCOMPARE(moved.get().tracks.at(1).id, leadId);
    QCOMPARE(moved.get().tracks.at(2).id, harmonyId);
    QCOMPARE(moved.get().tracks.at(1).clips.first().id, clipId);
    QCOMPARE(apply(QStringLiteral("tracks.set_color"),
                   {
                       {"track_id",    leadId.value()},
                       {"color_index", 3             }
    }),
             QString{});
    QCOMPARE(apply(QStringLiteral("clips.rename"),
                   {
                       {"clip_id", clipId.value()},
                       {"name",    "Verse"       }
    }),
             QString{});
    const auto organized = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(organized);
    QCOMPARE(organized.get().tracks.at(1).data.colorIndex, 3);
    QCOMPARE(organized.get().tracks.at(1).clips.first().data.properties.name,
             QStringLiteral("Verse"));
    const auto retained = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(retained);
    QCOMPARE(retained.get().size(), notesBefore.get().size());
    for (qsizetype index = 0; index < notesBefore.get().size(); ++index) {
        QCOMPARE(retained.get().at(index).id, notesBefore.get().at(index).id);
    }
    const auto trackContent = [](const QJsonObject &snapshot, qsizetype index) {
        return snapshot.value(QStringLiteral("content"))
            .toObject()
            .value(QStringLiteral("tracks"))
            .toArray()
            .at(index)
            .toObject();
    };
    auto expectedClips = trackContent(original, 0).value(QStringLiteral("clips")).toArray();
    auto expectedClip = expectedClips.first().toObject();
    expectedClip.insert(QStringLiteral("name"), QStringLiteral("Verse"));
    expectedClips[0] = expectedClip;
    QCOMPARE(trackContent(checkpoints.last(), 1).value(QStringLiteral("clips")).toArray(),
             expectedClips);
    QCOMPARE(checkpoints.last()
                 .value(QStringLiteral("content"))
                 .toObject()
                 .value(QStringLiteral("tracks"))
                 .toArray()
                 .last(),
             originalHarmony);
    QCOMPARE(apply(QStringLiteral("clips.remove"),
                   {
                       {"clip_ids", QJsonArray{clipId.value()}}
    }),
             QString{});
    const auto removedClip = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(removedClip);
    QVERIFY(removedClip.get().tracks.at(1).clips.isEmpty());
    QCOMPARE(apply(QStringLiteral("tracks.remove"),
                   {
                       {"track_ids", QJsonArray{scratchId.value()}}
    }),
             QString{});
    const auto final = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(final);
    QCOMPARE(final.get().tracks.size(), 2);
    QCOMPARE(final.get().tracks.first().id, leadId);
    QCOMPARE(final.get().tracks.last().id, harmonyId);
    QCOMPARE(checkpoints.last()
                 .value(QStringLiteral("content"))
                 .toObject()
                 .value(QStringLiteral("tracks"))
                 .toArray()
                 .last(),
             originalHarmony);
    fixture.verifyHistorySnapshots(registry, checkpoints, initialUndo);
}

void AutomationProtocolTests::parameterQueryBoundsSamplesAndPreservesAnchors() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, lyricTrack()));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    CurveDraftDto first;
    first.values = {6000, 6010, 6020, 6030, 6040, 6050, 6060, 6070};
    CurveDraftDto second;
    second.localStart = 100;
    second.values = {6100, 6110, 6120, 6130};
    CurveDraftDto anchor;
    anchor.type = CurveDraftDto::Type::Anchor;
    anchor.nodes = {
        {20, 6200, AnchorNode::Linear },
        {40, 6400, AnchorNode::Hermite}
    };
    auto outside = anchor;
    outside.nodes = {
        {200, 6500, AnchorNode::Linear },
        {240, 6600, AnchorNode::Hermite}
    };
    QVERIFY(runtime.parameters().replaceParameter(commandContext(runtime), clip, ParamInfo::Pitch,
                                                  Param::Edited, {first, second, anchor, outside}));
    const auto stored = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                          clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(stored);
    const auto anchorId = stored.get().curves.at(2).id.value();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *beforeUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    QJsonObject arguments{
        {QStringLiteral("document_id"), before.documentId.toString()             },
        {QStringLiteral("clip_id"),     clip.value()                             },
        {QStringLiteral("name"),        QStringLiteral("pitch")                  },
        {QStringLiteral("layer"),       QStringLiteral("edited")                 },
        {QStringLiteral("range"),
         QJsonObject{{QStringLiteral("start"), 10}, {QStringLiteral("end"), 125}}},
        {QStringLiteral("max_points"),  6                                        },
    };
    const auto queried = registry.invoke(QStringLiteral("parameters.get"), arguments);
    QVERIFY2(queried, qPrintable(errorMessage(queried)));
    const auto snapshot = queried.get().value(QStringLiteral("snapshot")).toObject();
    QCOMPARE(snapshot.value(QStringLiteral("source_point_count")).toInt(), 12);
    QCOMPARE(snapshot.value(QStringLiteral("returned_point_count")).toInt(), 6);
    QVERIFY(snapshot.value(QStringLiteral("downsampled")).toBool());
    const auto curves = snapshot.value(QStringLiteral("curves")).toArray();
    QCOMPARE(curves.size(), 3);
    const auto firstDraw = curves.at(0).toObject();
    QCOMPARE(firstDraw.value(QStringLiteral("local_start")).toInt(), 10);
    QCOMPARE(firstDraw.value(QStringLiteral("step")).toInt(), 15);
    QCOMPARE(firstDraw.value(QStringLiteral("values")).toArray(), (QJsonArray{6020, 6050}));
    const auto secondDraw = curves.at(1).toObject();
    QCOMPARE(secondDraw.value(QStringLiteral("local_start")).toInt(), 100);
    QCOMPARE(secondDraw.value(QStringLiteral("step")).toInt(), 10);
    QCOMPARE(secondDraw.value(QStringLiteral("values")).toArray(), (QJsonArray{6100, 6120}));
    const auto exactAnchor = curves.at(2).toObject();
    QCOMPARE(exactAnchor.value(QStringLiteral("curve_id")).toInt(), anchorId);
    const auto nodes = exactAnchor.value(QStringLiteral("nodes")).toArray();
    QCOMPARE(nodes.size(), 2);
    QCOMPARE(nodes.first().toObject().value(QStringLiteral("position")).toInt(), 20);
    QCOMPARE(nodes.last().toObject().value(QStringLiteral("position")).toInt(), 40);
    QCOMPARE(nodes.last().toObject().value(QStringLiteral("value")).toInt(), 6400);

    for (int budget : {1, 3}) {
        arguments.insert(QStringLiteral("max_points"), budget);
        const auto insufficient = registry.invoke(QStringLiteral("parameters.get"), arguments);
        QVERIFY(!insufficient);
        QCOMPARE(insufficient.getError().code, AutomationErrorCode::InvalidArgument);
        QCOMPARE(insufficient.getError().fieldPath, QStringLiteral("max_points"));
    }
    arguments.remove(QStringLiteral("max_points"));
    arguments.remove(QStringLiteral("range"));
    const auto complete = registry.invoke(QStringLiteral("parameters.get"), arguments);
    QVERIFY2(complete, qPrintable(errorMessage(complete)));
    const auto completeSnapshot = complete.get().value(QStringLiteral("snapshot")).toObject();
    QVERIFY(!completeSnapshot.value(QStringLiteral("downsampled")).toBool());
    QCOMPARE(completeSnapshot.value(QStringLiteral("returned_point_count")).toInt(), 16);
    QCOMPARE(completeSnapshot.value(QStringLiteral("curves"))
                 .toArray()
                 .first()
                 .toObject()
                 .value(QStringLiteral("values"))
                 .toArray(),
             (QJsonArray{6000, 6010, 6020, 6030, 6040, 6050, 6060, 6070}));
    arguments.insert(QStringLiteral("range"),
                     QJsonObject{
                         {QStringLiteral("start"), 135},
                         {QStringLiteral("end"),   190}
    });
    const auto empty = registry.invoke(QStringLiteral("parameters.get"), arguments);
    QVERIFY2(empty, qPrintable(errorMessage(empty)));
    QVERIFY(empty.get()
                .value(QStringLiteral("snapshot"))
                .toObject()
                .value(QStringLiteral("curves"))
                .toArray()
                .isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), beforeUndo);
}

void AutomationProtocolTests::publicTraceRejectsIncompatibleSamplePhases() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    CurveDraftDto first;
    first.localStart = 100;
    first.values = {5800, 5820};
    auto second = first;
    second.localStart = 130;
    second.values = {5800, 5820, 5840, 5860};
    CurveDraftDto edited;
    edited.localStart = 123;
    edited.values = {6010, 6020, 6030, 6040, 6050, 6060, 6070, 6080};
    track.clips.first().params.append({
        ParamInfo::Pitch, Param::Original, {first, second}
    });
    track.clips.first().params.append({ParamInfo::Pitch, Param::Edited, {edited}});
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const auto trace = [&](int start, int end) {
        auto arguments = commandArguments(runtime.documentVersion());
        arguments.insert(QStringLiteral("clip_id"), clip.value());
        arguments.insert(QStringLiteral("name"), QStringLiteral("pitch"));
        arguments.insert(QStringLiteral("local_start"), start);
        arguments.insert(QStringLiteral("local_end"), end);
        return registry.invoke(QStringLiteral("parameters.trace"), arguments);
    };
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
    for (const auto &[start, end] : {
             std::pair{135, 145},
             std::pair{100, 145},
             std::pair{133, 144}
    }) {
        const auto rejected = trace(start, end);
        QVERIFY(!rejected);
        QCOMPARE(rejected.getError().code, AutomationErrorCode::InvalidArgument);
        QCOMPARE(rejected.getError().fieldPath, QStringLiteral("local_end"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), beforeModel);
        QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
    }
    const auto applied = trace(100, 110);
    QVERIFY2(applied, qPrintable(errorMessage(applied)));
    const auto after =
        runtime.parameters().getParameter(before.documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(after);
    QCOMPARE(after.get().curves.size(), 2);
    QCOMPARE(after.get().curves.first().values, first.values);
    QCOMPARE(after.get().curves.last().localStart, edited.localStart);
    QCOMPARE(after.get().curves.last().step, edited.step);
    QCOMPARE(after.get().curves.last().values, edited.values);
    const auto aligned = trace(133, 143);
    QVERIFY2(aligned, qPrintable(errorMessage(aligned)));
    const auto updated =
        runtime.parameters().getParameter(before.documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(updated);
    QCOMPARE(updated.get().curves.size(), 2);
    QCOMPARE(updated.get().curves.last().localStart, 123);
    QCOMPARE(updated.get().curves.last().step, 5);
    QCOMPARE(updated.get().curves.last().values,
             (QList<int>{6010, 6020, 5812, 5832, 6050, 6060, 6070, 6080}));
}

void AutomationProtocolTests::publicTracePreservesWholeCurveOriginsAndAnchors() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    CurveDraftDto preroll;
    preroll.localStart = -3;
    preroll.values = {5700, 5800, 5900, 6000};
    CurveDraftDto shifted;
    shifted.localStart = 123;
    shifted.values = {6010, 6020, 6030, 6040, 6050, 6060, 6070, 6080};
    CurveDraftDto anchor;
    anchor.type = CurveDraftDto::Type::Anchor;
    anchor.nodes = {
        {131, 6100, AnchorNode::Linear },
        {157, 6200, AnchorNode::Hermite}
    };
    track.clips.first().params.append({
        ParamInfo::Pitch, Param::Original, {preroll, shifted}
    });
    track.clips.first().params.append({ParamInfo::Pitch, Param::Edited, {anchor}});
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto before = runtime.documentVersion();
    const auto project = runtime.project().getProject(before.documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    const auto initial =
        runtime.parameters().getParameter(before.documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(initial);
    QCOMPARE(initial.get().curves.size(), 1);
    const auto &existing = initial.get().curves.first();
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    auto arguments = commandArguments(before);
    arguments.insert(QStringLiteral("clip_id"), clip.value());
    arguments.insert(QStringLiteral("name"), QStringLiteral("pitch"));
    const auto applied = registry.invoke(QStringLiteral("parameters.trace"), arguments);
    QVERIFY2(applied, qPrintable(errorMessage(applied)));
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    const auto after =
        runtime.parameters().getParameter(before.documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(after);
    const auto &curves = after.get().curves;
    QCOMPARE(curves.size(), 3);
    QCOMPARE(curves.first().localStart, 2);
    QCOMPARE(curves.first().values, (QList<int>{5800, 5900, 6000}));
    QCOMPARE(curves.at(1).localStart, shifted.localStart);
    QCOMPARE(curves.at(1).step, shifted.step);
    QCOMPARE(curves.at(1).values, shifted.values);
    const auto &retained = curves.last();
    QCOMPARE(retained.id, existing.id);
    QCOMPARE(retained.nodes.size(), anchor.nodes.size());
    for (qsizetype i = 0; i < anchor.nodes.size(); ++i) {
        QCOMPARE(retained.nodes.at(i).id, existing.nodes.at(i).id);
        QCOMPARE(retained.nodes.at(i).position, anchor.nodes.at(i).position);
        QCOMPARE(retained.nodes.at(i).value, anchor.nodes.at(i).value);
        QCOMPARE(retained.nodes.at(i).interpolation, anchor.nodes.at(i).interpolation);
    }
}

void AutomationProtocolTests::publicParameterEditsPreserveCurvesAndUndo() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    CurveDraftDto originalDraw;
    originalDraw.localStart = 100;
    for (int index = 0; index < 41; ++index)
        originalDraw.values.append(5800 + index * 2);
    track.clips.first().params.append({ParamInfo::Pitch, Param::Original, {originalDraw}});
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    QJsonObject draw{
        {"type",        "draw"                      },
        {"local_start", 20                          },
        {"step",        10                          },
        {"values",      QJsonArray{6000, 6010, 6020}}
    };
    QJsonObject firstNode{
        {"position",      480     },
        {"value",         6400    },
        {"interpolation", "linear"}
    };
    QJsonObject lastNode{
        {"position",      960      },
        {"value",         6600     },
        {"interpolation", "hermite"}
    };
    QJsonObject anchor{
        {"type",  "anchor"                       },
        {"nodes", QJsonArray{firstNode, lastNode}}
    };
    const auto edit = [&](const QString &tool, QJsonObject arguments) {
        const auto command = commandArguments(runtime.documentVersion());
        for (auto it = command.begin(); it != command.end(); ++it)
            arguments.insert(it.key(), it.value());
        arguments.insert(QStringLiteral("clip_id"), clip.value());
        arguments.insert(QStringLiteral("name"), QStringLiteral("pitch"));
        return registry.invoke(tool, arguments);
    };
    const auto replace = [&](const QJsonArray &curves) {
        return edit(QStringLiteral("parameters.replace"), {
                                                              {"curves", curves}
        });
    };
    fixture.runtimeFixture.history()->reset();
    const auto emptyProject = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *initialUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    const auto replaced = replace({draw, anchor});
    QVERIFY2(replaced, qPrintable(errorMessage(replaced)));
    const auto initial = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                           clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(initial);
    QCOMPARE(initial.get().curves.size(), 2);
    const auto &storedDraw = initial.get().curves.first();
    const auto &storedAnchor = initial.get().curves.last();
    QCOMPARE(storedDraw.type, CurveDraftDto::Type::Draw);
    QCOMPARE(storedDraw.localStart, 20);
    QCOMPARE(storedDraw.step, 10);
    QCOMPARE(storedDraw.values, (QList<int>{6000, 6010, 6020}));
    QCOMPARE(storedAnchor.type, CurveDraftDto::Type::Anchor);
    QCOMPARE(storedAnchor.nodes.size(), 2);
    QCOMPARE(storedAnchor.nodes.first().position, 480);
    QCOMPARE(storedAnchor.nodes.first().value, 6400);
    QCOMPARE(storedAnchor.nodes.first().interpolation, AnchorNode::Linear);
    QCOMPARE(storedAnchor.nodes.last().position, 960);
    QCOMPARE(storedAnchor.nodes.last().interpolation, AnchorNode::Hermite);
    QVERIFY(storedDraw.id.isValid() && storedAnchor.id.isValid());
    QVERIFY(storedAnchor.nodes.first().id.isValid() && storedAnchor.nodes.last().id.isValid());
    draw.insert(QStringLiteral("values"), QJsonArray{6100, 6110, 6120});
    lastNode.insert(QStringLiteral("value"), 6700);
    anchor.insert(QStringLiteral("nodes"), QJsonArray{firstNode, lastNode});
    const auto updated = replace({draw, anchor});
    QVERIFY2(updated, qPrintable(errorMessage(updated)));
    const auto edited = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                          clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(edited);
    QCOMPARE(edited.get().curves.size(), 2);
    QCOMPARE(edited.get().curves.first().values, (QList<int>{6100, 6110, 6120}));
    QCOMPARE(edited.get().curves.last().nodes.last().value, 6700);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto restored = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                            clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(restored);
    QCOMPARE(restored.get().curves.size(), 2);
    QCOMPARE(restored.get().curves.first().id, storedDraw.id);
    QCOMPARE(restored.get().curves.first().values, storedDraw.values);
    QCOMPARE(restored.get().curves.last().id, storedAnchor.id);
    QCOMPARE(restored.get().curves.last().nodes.last().id, storedAnchor.nodes.last().id);
    QCOMPARE(restored.get().curves.last().nodes.last().value, storedAnchor.nodes.last().value);

    const auto beforeAnchors = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto versionBeforeAnchors = runtime.documentVersion();
    QList<QJsonObject> checkpoints{emptyProject, beforeAnchors};
    const auto checkpoint = [&] {
        checkpoints.append(TestSupport::projectSnapshot(fixture.runtimeFixture.model()));
    };
    const auto created = edit(
        QStringLiteral("parameters.create_anchor_curve"),
        {
            {"client_ref", "continuation"                                                    },
            {"anchors",
             QJsonArray{
                 QJsonObject{{"position", 1440}, {"value", 6500}, {"interpolation", "linear"}},
                 QJsonObject{{"position", 1920}, {"value", 6400}, {"interpolation", "step"}}}}
    });
    QVERIFY2(created, qPrintable(errorMessage(created)));
    checkpoint();
    int curveId = -1;
    for (const auto &value : created.get().value(QStringLiteral("created_objects")).toArray()) {
        const auto entry = value.toObject();
        if (entry.value(QStringLiteral("client_ref")).toString() == QStringLiteral("continuation"))
            curveId = entry.value(QStringLiteral("object"))
                          .toObject()
                          .value(QStringLiteral("id"))
                          .toInt(-1);
    }
    QVERIFY(curveId >= 0);
    const auto inserted =
        edit(QStringLiteral("parameters.insert_anchors"),
             {
                 {"curve_id", curveId                                                                        },
                 {"anchors",  QJsonArray{QJsonObject{{"position", 1560}, {"value", 6700}},
                                        QJsonObject{{"position", 1680},
                                                    {"value", 6600},
                                                    {"interpolation", "linear"}}}}
    });
    QVERIFY2(inserted, qPrintable(errorMessage(inserted)));
    checkpoint();
    const auto withAnchors = runtime.parameters().getParameter(
        runtime.documentVersion().documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(withAnchors);
    QCOMPARE(withAnchors.get().curves.size(), 3);
    const auto &continuation = withAnchors.get().curves.last();
    QCOMPARE(continuation.id.value(), curveId);
    QCOMPARE(continuation.nodes.size(), 4);
    const auto firstInsertedId = continuation.nodes.at(1).id;
    const auto secondInsertedId = continuation.nodes.at(2).id;
    QCOMPARE(continuation.nodes.at(1).position, 1560);
    QCOMPARE(continuation.nodes.at(1).interpolation, AnchorNode::Hermite);
    QCOMPARE(continuation.nodes.at(2).position, 1680);
    QCOMPARE(continuation.nodes.at(2).interpolation, AnchorNode::Linear);
    const auto moved =
        edit(QStringLiteral("parameters.move_anchors"),
             {
                 {"moves", QJsonArray{QJsonObject{{"anchor_id", firstInsertedId.value()},
                                                  {"position", 1500},
                                                  {"value", 6750}},
                                      QJsonObject{{"anchor_id", secondInsertedId.value()},
                                                  {"position", 1740},
                                                  {"value", 6650}}}}
    });
    QVERIFY2(moved, qPrintable(errorMessage(moved)));
    checkpoint();
    const auto afterMove = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                             clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(afterMove);
    const auto &movedCurve = afterMove.get().curves.last();
    QCOMPARE(movedCurve.id, continuation.id);
    QCOMPARE(movedCurve.nodes.at(1).id, firstInsertedId);
    QCOMPARE(movedCurve.nodes.at(1).position, 1500);
    QCOMPARE(movedCurve.nodes.at(1).value, 6750);
    QCOMPARE(movedCurve.nodes.at(2).id, secondInsertedId);
    QCOMPARE(movedCurve.nodes.at(2).position, 1740);
    QCOMPARE(movedCurve.nodes.at(2).value, 6650);
    QCOMPARE(afterMove.get().curves.first().values, storedDraw.values);
    QCOMPARE(afterMove.get().curves.at(1).id, storedAnchor.id);
    const auto interpolation =
        edit(QStringLiteral("parameters.set_anchor_interpolation"),
             {
                 {"anchor_ids",    QJsonArray{firstInsertedId.value(), secondInsertedId.value()}},
                 {"interpolation", "step"                                                       }
    });
    QVERIFY2(interpolation, qPrintable(errorMessage(interpolation)));
    checkpoint();
    const auto stepped = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                           clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(stepped);
    QCOMPARE(stepped.get().curves.last().nodes.at(1).id, firstInsertedId);
    QCOMPARE(stepped.get().curves.last().nodes.at(1).interpolation, AnchorNode::None);
    QCOMPARE(stepped.get().curves.last().nodes.at(2).id, secondInsertedId);
    QCOMPARE(stepped.get().curves.last().nodes.at(2).interpolation, AnchorNode::None);
    const auto removed = edit(QStringLiteral("parameters.remove_anchors"),
                              {
                                  {"anchor_ids", QJsonArray{firstInsertedId.value()}}
    });
    QVERIFY2(removed, qPrintable(errorMessage(removed)));
    checkpoint();
    const auto shortened = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                             clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(shortened);
    const auto &remaining = shortened.get().curves.last();
    QCOMPARE(remaining.nodes.size(), 3);
    QCOMPARE(remaining.nodes.first().id, continuation.nodes.first().id);
    QCOMPARE(remaining.nodes.at(1).id, secondInsertedId);
    QCOMPARE(remaining.nodes.at(1).position, 1740);
    QCOMPARE(remaining.nodes.at(1).value, 6650);
    QCOMPARE(remaining.nodes.at(1).interpolation, AnchorNode::None);
    QCOMPARE(remaining.nodes.last().id, continuation.nodes.last().id);
    const auto merged =
        edit(QStringLiteral("parameters.merge_anchor_curves"),
             {
                 {"target_curve_id", storedAnchor.id.value()},
                 {"source_curve_id", curveId                }
    });
    QVERIFY2(merged, qPrintable(errorMessage(merged)));
    checkpoint();
    const auto combined = runtime.parameters().getParameter(runtime.documentVersion().documentId,
                                                            clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(combined);
    QCOMPARE(combined.get().curves.size(), 2);
    QCOMPARE(combined.get().curves.first().id, storedDraw.id);
    QCOMPARE(combined.get().curves.first().values, storedDraw.values);
    const auto &combinedAnchors = combined.get().curves.last();
    QCOMPARE(combinedAnchors.id, storedAnchor.id);
    QCOMPARE(combinedAnchors.nodes.size(), storedAnchor.nodes.size() + remaining.nodes.size());
    auto expectedNodes = storedAnchor.nodes;
    expectedNodes.append(remaining.nodes);
    for (qsizetype index = 0; index < expectedNodes.size(); ++index) {
        QCOMPARE(combinedAnchors.nodes.at(index).id, expectedNodes.at(index).id);
        QCOMPARE(combinedAnchors.nodes.at(index).position, expectedNodes.at(index).position);
        QCOMPARE(combinedAnchors.nodes.at(index).value, expectedNodes.at(index).value);
        QCOMPARE(combinedAnchors.nodes.at(index).interpolation,
                 expectedNodes.at(index).interpolation);
    }
    QCOMPARE(runtime.documentVersion().revision, versionBeforeAnchors.revision + 6);

    const auto sampleAt = [](const ParameterSnapshotDto &parameter,
                             const int tick) -> std::optional<int> {
        for (const auto &curve : parameter.curves) {
            if (curve.type != CurveDraftDto::Type::Draw || tick < curve.localStart)
                continue;
            const auto index = (tick - curve.localStart) / curve.step;
            if (index < curve.values.size())
                return curve.values.at(index);
        }
        return std::nullopt;
    };
    const auto trace = [&](const int start, const int end) {
        return edit(QStringLiteral("parameters.trace"),
                    {
                        {"local_start", start},
                        {"local_end",   end  }
        });
    };
    const auto traced = trace(100, 300);
    QVERIFY2(traced, qPrintable(errorMessage(traced)));
    QVERIFY(traced.get().value(QStringLiteral("changed")).toBool());
    checkpoint();
    const auto tracedPitch = runtime.parameters().getParameter(
        runtime.documentVersion().documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(tracedPitch);
    QCOMPARE(sampleAt(tracedPitch.get(), 120), std::optional<int>{5808});
    QCOMPARE(sampleAt(tracedPitch.get(), 200), std::optional<int>{5840});
    QCOMPARE(sampleAt(tracedPitch.get(), 280), std::optional<int>{5872});
    const auto erased =
        edit(QStringLiteral("parameters.erase"), {
                                                     {"local_start", 180},
                                                     {"local_end",   220}
    });
    QVERIFY2(erased, qPrintable(errorMessage(erased)));
    QVERIFY(erased.get().value(QStringLiteral("changed")).toBool());
    checkpoint();
    const auto erasedPitch = runtime.parameters().getParameter(
        runtime.documentVersion().documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(erasedPitch);
    QVERIFY(!sampleAt(erasedPitch.get(), 200));
    QCOMPARE(sampleAt(erasedPitch.get(), 120), std::optional<int>{5808});
    QCOMPARE(sampleAt(erasedPitch.get(), 280), std::optional<int>{5872});
    const auto retraced = trace(180, 220);
    QVERIFY2(retraced, qPrintable(errorMessage(retraced)));
    QVERIFY(retraced.get().value(QStringLiteral("changed")).toBool());
    checkpoint();
    const auto restoredPitch = runtime.parameters().getParameter(
        runtime.documentVersion().documentId, clip, ParamInfo::Pitch, Param::Edited);
    QVERIFY(restoredPitch);
    QCOMPARE(sampleAt(restoredPitch.get(), 200), std::optional<int>{5840});
    for (const auto &parameter : {tracedPitch.get(), erasedPitch.get(), restoredPitch.get()}) {
        QCOMPARE(sampleAt(parameter, 20), std::optional<int>{6000});
        QCOMPARE(sampleAt(parameter, 40), std::optional<int>{6020});
        int retainedAnchors = 0;
        for (const auto &curve : parameter.curves) {
            if (curve.type != CurveDraftDto::Type::Anchor)
                continue;
            ++retainedAnchors;
            QCOMPARE(curve.id, combinedAnchors.id);
            QCOMPARE(curve.nodes.size(), expectedNodes.size());
            for (qsizetype index = 0; index < expectedNodes.size(); ++index) {
                QCOMPARE(curve.nodes.at(index).id, expectedNodes.at(index).id);
                QCOMPARE(curve.nodes.at(index).position, expectedNodes.at(index).position);
                QCOMPARE(curve.nodes.at(index).value, expectedNodes.at(index).value);
                QCOMPARE(curve.nodes.at(index).interpolation,
                         expectedNodes.at(index).interpolation);
            }
        }
        QCOMPARE(retainedAnchors, 1);
    }
    const auto originalPitch = runtime.parameters().getParameter(
        runtime.documentVersion().documentId, clip, ParamInfo::Pitch, Param::Original);
    QVERIFY(originalPitch);
    QCOMPARE(originalPitch.get().curves.size(), 1);
    QCOMPARE(originalPitch.get().curves.first().localStart, originalDraw.localStart);
    QCOMPARE(originalPitch.get().curves.first().step, originalDraw.step);
    QCOMPARE(originalPitch.get().curves.first().values, originalDraw.values);
    QCOMPARE(runtime.documentVersion().revision, versionBeforeAnchors.revision + 9);
    fixture.verifyHistorySnapshots(registry, checkpoints, initialUndo);
}

void AutomationProtocolTests::phonemeNamesUseTheEffectiveLanguageAndResetOffsets_data() {
    QTest::addColumn<bool>("inherit");
    QTest::newRow("explicit-note-language") << false;
    QTest::newRow("inherited-singer-fallback") << true;
}

void AutomationProtocolTests::phonemeNamesUseTheEffectiveLanguageAndResetOffsets() {
    QFETCH(bool, inherit);
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    auto &draft = track.clips.first().notes.first();
    if (inherit)
        draft.language.clear();
    const auto expectedLanguage = inherit ? QStringLiteral("cmn") : QStringLiteral("eng");
    PhonemeName onset;
    onset.name = QStringLiteral("l");
    onset.language = expectedLanguage;
    PhonemeName vowel;
    vowel.name = QStringLiteral("a");
    vowel.language = expectedLanguage;
    vowel.isOnset = true;
    draft.phonemes.nameSeq.original = {onset, vowel};
    draft.phonemes.offsetSeq.original = {0, 50};
    draft.phonemes.offsetSeq.edited = {0, 80};
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    const auto notes = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(notes && !notes.get().isEmpty());
    const auto original = notes.get().first();
    QVERIFY(!original.data.phonemes.offsetSeq.edited.isEmpty());
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    auto arguments = commandArguments(runtime.documentVersion());
    arguments.insert(QStringLiteral("clip_id"), clip.value());
    arguments.insert(QStringLiteral("note_id"), original.id.value());
    arguments.insert(QStringLiteral("phonemes"), QJsonArray{
                                                     QJsonObject{{"symbol", "m"}},
                                                     QJsonObject{{"symbol", "a"}, {"onset", true}},
                                                     QJsonObject{{"symbol", "n"}}
    });
    fixture.runtimeFixture.history()->reset();
    const auto originalModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto offsetVersion = runtime.documentVersion();
    auto offsetArguments = commandArguments(offsetVersion);
    offsetArguments.insert(QStringLiteral("clip_id"), clip.value());
    offsetArguments.insert(QStringLiteral("note_id"), original.id.value());
    offsetArguments.insert(QStringLiteral("offsets"), QJsonArray{0, 90});
    const auto retimed =
        registry.invoke(QStringLiteral("notes.set_phoneme_offsets"), offsetArguments);
    QVERIFY2(retimed, qPrintable(errorMessage(retimed)));
    const auto retimedNotes = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(retimedNotes);
    QCOMPARE(retimedNotes.get().first().id, original.id);
    QCOMPARE(retimedNotes.get().first().data.phonemes.offsetSeq.edited, (QList<int>{0, 90}));
    QCOMPARE(retimedNotes.get().first().data.phonemes.nameSeq.original,
             original.data.phonemes.nameSeq.original);
    QCOMPARE(runtime.documentVersion().revision, offsetVersion.revision + 1);
    const auto retimedModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    auto resetOffsets = commandArguments(runtime.documentVersion());
    resetOffsets.insert(QStringLiteral("clip_id"), clip.value());
    resetOffsets.insert(QStringLiteral("note_ids"), QJsonArray{original.id.value()});
    const auto offsetsReset =
        registry.invoke(QStringLiteral("notes.reset_phoneme_offsets"), resetOffsets);
    QVERIFY2(offsetsReset, qPrintable(errorMessage(offsetsReset)));
    const auto resetNotes = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(resetNotes);
    QVERIFY(resetNotes.get().first().data.phonemes.offsetSeq.edited.isEmpty());
    QCOMPARE(resetNotes.get().first().data.phonemes.offsetSeq.original,
             original.data.phonemes.offsetSeq.original);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), retimedModel);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), originalModel);
    QVERIFY(!fixture.runtimeFixture.history()->canUndo());
    arguments.insert(QStringLiteral("base_revision"), qint64(runtime.documentVersion().revision));
    const auto set = registry.invoke(QStringLiteral("notes.set_phonemes"), arguments);
    QVERIFY2(set, qPrintable(errorMessage(set)));
    const auto after = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(after);
    const auto changed = after.get().first();
    QCOMPARE(changed.id, original.id);
    QCOMPARE(changed.data.language, draft.language);
    QCOMPARE(changed.data.lyric, draft.lyric);
    QCOMPARE(changed.data.phonemes.nameSeq.original, original.data.phonemes.nameSeq.original);
    QVERIFY(changed.data.phonemes.offsetSeq.edited.isEmpty());
    QStringList names;
    for (const auto &phoneme : changed.data.phonemes.nameSeq.edited) {
        names.append(phoneme.name);
        QCOMPARE(phoneme.language, expectedLanguage);
    }
    QCOMPARE(names, (QStringList{QStringLiteral("m"), QStringLiteral("a"), QStringLiteral("n")}));
    const QJsonObject query{
        {"document_id", runtime.documentVersion().documentId.toString()},
        {"clip_id",     clip.value()                                   }
    };
    const auto listed = registry.invoke(QStringLiteral("notes.list"), query);
    QVERIFY2(listed, qPrintable(errorMessage(listed)));
    const auto snapshot = listed.get()["notes"].toArray().first().toObject();
    QCOMPARE(snapshot["phoneme_source"].toString(), QStringLiteral("edited"));
    QCOMPARE(snapshot["phoneme_offset_source"].toString(), QStringLiteral("none"));
    const auto sequence = snapshot["phonemes"].toArray();
    QVERIFY(!sequence.first().toObject().contains("offset"));
    QCOMPARE(sequence.first().toObject()["onset"].toBool(true), false);
    QCOMPARE(sequence.at(1).toObject()["onset"].toBool(), true);
    const auto editedModel = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    auto resetArguments = commandArguments(runtime.documentVersion());
    resetArguments.insert(QStringLiteral("clip_id"), clip.value());
    resetArguments.insert(QStringLiteral("note_id"), original.id.value());
    const auto reset = registry.invoke(QStringLiteral("notes.reset_phonemes"), resetArguments);
    QVERIFY2(reset, qPrintable(errorMessage(reset)));
    const auto restored = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(restored);
    const auto &phonemes = restored.get().first().data.phonemes;
    QCOMPARE(phonemes.nameSeq.original, original.data.phonemes.nameSeq.original);
    QCOMPARE(phonemes.offsetSeq.original, original.data.phonemes.offsetSeq.original);
    QVERIFY(phonemes.nameSeq.edited.isEmpty());
    QVERIFY(phonemes.offsetSeq.edited.isEmpty());
    const auto resetSnapshot = registry.invoke(QStringLiteral("notes.list"), query);
    QVERIFY(resetSnapshot);
    const auto resetNote = resetSnapshot.get()["notes"].toArray().first().toObject();
    QCOMPARE(resetNote["phoneme_source"].toString(), QStringLiteral("original"));
    QCOMPARE(resetNote["phoneme_offset_source"].toString(), QStringLiteral("original"));
    QCOMPARE(resetNote["phonemes"].toArray().last().toObject()["offset"].toInt(), 50);
    QVERIFY(resetNote["phonemes"].toArray().last().toObject()["onset"].toBool());
    const auto resetVersion = runtime.documentVersion();
    const auto *resetUndo = fixture.runtimeFixture.history()->nextUndoEntry();
    resetArguments.insert(QStringLiteral("base_revision"), qint64(resetVersion.revision));
    QVERIFY(registry.invoke(QStringLiteral("notes.reset_phonemes"), resetArguments));
    QCOMPARE(runtime.documentVersion(), resetVersion);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), resetUndo);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), editedModel);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto undone = runtime.notes().getNotes(runtime.documentVersion().documentId, clip);
    QVERIFY(undone);
    QCOMPARE(undone.get().first().data.phonemes.nameSeq.edited,
             original.data.phonemes.nameSeq.edited);
    QCOMPARE(undone.get().first().data.phonemes.offsetSeq.edited,
             original.data.phonemes.offsetSeq.edited);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), originalModel);
    QVERIFY(!fixture.runtimeFixture.history()->canUndo());
}

void AutomationProtocolTests::insertedPhonemesPreserveTimingAndRejectPartialOffsets() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    track.clips.first().notes.clear();
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clipId = project.get().tracks.first().clips.first().id;
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const QJsonArray names{
        QJsonObject{{QStringLiteral("symbol"), QStringLiteral("l")},
                    {QStringLiteral("onset"), false},
                    {QStringLiteral("language"), QStringLiteral("eng")}},
        QJsonObject{{QStringLiteral("symbol"), QStringLiteral("a")},
                    {QStringLiteral("onset"), true},
                    {QStringLiteral("language"), QStringLiteral("eng")}},
    };
    auto timed = names;
    for (int index = 0; index < timed.size(); ++index) {
        auto phoneme = timed.at(index).toObject();
        phoneme.insert(QStringLiteral("offset"), index * 60);
        timed[index] = phoneme;
    }
    const auto note = [](int start, const QJsonArray &phonemes) {
        return QJsonObject{
            {QStringLiteral("local_start"), start               },
            {QStringLiteral("length"),      240                 },
            {QStringLiteral("key_index"),   60                  },
            {QStringLiteral("lyric"),       QStringLiteral("la")},
            {QStringLiteral("phonemes"),    phonemes            }
        };
    };
    auto input = commandArguments(runtime.documentVersion());
    input.insert(QStringLiteral("clip_id"), clipId.value());
    auto manual =
        note(0, {
                    QJsonObject{{"symbol", "l"}},
                    QJsonObject{{"symbol", "a"}, {"onset", true}}
    });
    manual.insert(QStringLiteral("pronunciation"), QStringLiteral("la"));
    const QJsonArray candidates{QStringLiteral("la"), QStringLiteral("lah")};
    manual.insert(QStringLiteral("pronunciation_candidates"), candidates);
    manual.insert(QStringLiteral("language"),
                  QJsonObject{
                      {QStringLiteral("mode"),        QStringLiteral("explicit")},
                      {QStringLiteral("language_id"), QStringLiteral("eng")     }
    });
    auto unknownLanguage = note(480, timed);
    // An unspecified note follows the voice source instead of declaring a state.
    unknownLanguage.insert(QStringLiteral("language"),
                           QJsonObject{
                               {QStringLiteral("mode"), QStringLiteral("unspecified")}
    });
    input.insert(QStringLiteral("notes"), QJsonArray{manual, unknownLanguage});
    const auto inserted = registry.invoke(QStringLiteral("notes.insert"), input);
    QVERIFY2(inserted, qPrintable(errorMessage(inserted)));
    const auto version = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
    const auto listed =
        registry.invoke(QStringLiteral("notes.list"),
                        {
                            {QStringLiteral("document_id"), version.documentId.toString()},
                            {QStringLiteral("clip_id"),     clipId.value()               },
    });
    QVERIFY2(listed, qPrintable(errorMessage(listed)));
    const auto notes = listed.get().value(QStringLiteral("notes")).toArray();
    QCOMPARE(notes.size(), 2);
    QCOMPARE(notes.first().toObject().value(QStringLiteral("phonemes")).toArray(), names);
    QCOMPARE(notes.last().toObject().value(QStringLiteral("phonemes")).toArray(), timed);
    const auto manualResult = notes.first().toObject();
    QCOMPARE(manualResult["phoneme_source"].toString(), QStringLiteral("edited"));
    QCOMPARE(manualResult["phoneme_offset_source"].toString(), QStringLiteral("none"));
    QCOMPARE(manualResult.value(QStringLiteral("pronunciation")).toObject(),
             QJsonObject({
                 {QStringLiteral("value"),  QStringLiteral("la")    },
                 {QStringLiteral("source"), QStringLiteral("edited")}
    }));
    QCOMPARE(manualResult.value(QStringLiteral("pronunciation_candidates")).toArray(), candidates);
    QCOMPARE(manualResult.value(QStringLiteral("language")).toString(), QStringLiteral("eng"));
    const auto unknownResult = notes.last().toObject();
    QCOMPARE(unknownResult["phoneme_offset_source"].toString(), QStringLiteral("edited"));
    // An empty language means the note leaves the language to the voice source.
    QVERIFY(unknownResult.value(QStringLiteral("language")).toString().isEmpty());
    QCOMPARE(unknownResult.value(QStringLiteral("pronunciation"))
                 .toObject()
                 .value(QStringLiteral("source"))
                 .toString(),
             QStringLiteral("original"));
    QVERIFY(unknownResult.value(QStringLiteral("pronunciation_candidates")).toArray().isEmpty());
    auto partial = timed;
    partial[1] = names.at(1);
    input = commandArguments(version);
    input.insert(QStringLiteral("clip_id"), clipId.value());
    input.insert(QStringLiteral("notes"), QJsonArray{note(960, names), note(1440, partial)});
    const auto rejected = registry.invoke(QStringLiteral("notes.insert"), input);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, AutomationErrorCode::InvalidArgument);
    QCOMPARE(rejected.getError().fieldPath, QStringLiteral("notes.1.phonemes"));
    for (const auto offset : {-10, 9999}) {
        auto invalid = timed;
        auto last = timed.last().toObject();
        last["offset"] = offset;
        invalid[1] = last;
        input["notes"] = QJsonArray{note(960, names), note(1440, invalid)};
        const auto result = registry.invoke("notes.insert", input);
        QVERIFY(!result);
        QCOMPARE(result.getError().code, AutomationErrorCode::InvalidArgument);
        QCOMPARE(result.getError().fieldPath, QStringLiteral("notes.1.phonemes"));
    }
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), model);
    QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto restored = runtime.notes().getNotes(runtime.documentVersion().documentId, clipId);
    QVERIFY(restored && restored.get().isEmpty());
}

void AutomationProtocolTests::phonemesUseSingerRulesOnlyWhenAllOnsetsAreOmitted() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto rules = dir.filePath("cmn.json");
    QVERIFY(writeFile(rules, R"({"phonemeTypes":{"m":"C","a":"V"},
        "rules":[{"pattern":["C","V"],"onsets":[1]}]})"));
    auto track = lyricTrack();
    auto languages = track.singerInfo.languages();
    languages[0].setOnsetMode("rule");
    languages[0].setOnsetFile(rules);
    track.singerInfo.setLanguages(languages);
    track.clips.first().notes.clear();
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const QJsonObject query{
        {"document_id", runtime.documentVersion().documentId.toString()},
        {"clip_id",     clip.value()                                   }
    };
    const QJsonArray symbols{QJsonObject{{"symbol", "m"}}, QJsonObject{{"symbol", "a"}}};
    auto insert = commandArguments(runtime.documentVersion());
    insert["clip_id"] = clip.value();
    insert["idempotency_key"] = "infer-once";
    insert["notes"] = QJsonArray{
        QJsonObject{{"local_start", 0}, {"length", 480}, {"key_index", 60}, {"phonemes", symbols}}
    };
    const auto inserted = registry.invoke("notes.insert", insert);
    QVERIFY2(inserted, qPrintable(errorMessage(inserted)));
    const auto listed = registry.invoke("notes.list", query);
    QVERIFY2(listed, qPrintable(errorMessage(listed)));
    const auto note = listed.get()["notes"].toArray().first().toObject();
    const QJsonArray inferred{
        QJsonObject{{"symbol", "m"}, {"language", "cmn"}, {"onset", false}},
        QJsonObject{{"symbol", "a"}, {"language", "cmn"}, {"onset", true} }
    };
    QCOMPARE(note["phonemes"].toArray(), inferred);
    const auto version = runtime.documentVersion();
    auto edit = commandArguments(version);
    edit["clip_id"] = clip.value();
    edit["note_id"] = note["note_id"];
    auto partial = symbols;
    partial[0] = QJsonObject{
        {"symbol", "m"  },
        {"onset",  false}
    };
    edit["phonemes"] = partial;
    QVERIFY(!registry.invoke("notes.set_phonemes", edit));
    QCOMPARE(runtime.documentVersion(), version);

    const QJsonArray mixed{
        QJsonObject{{"symbol", "m"}, {"language", "eng"}, {"onset", true}},
        QJsonObject{{"symbol", "a"}, {"language", "cmn"}, {"onset", false}}
    };
    edit["phonemes"] = mixed;
    const auto changed = registry.invoke("notes.set_phonemes", edit);
    QVERIFY2(changed, qPrintable(errorMessage(changed)));
    const auto updated = registry.invoke("notes.list", query);
    QVERIFY(updated);
    const auto snapshot = updated.get()["notes"].toArray().first().toObject();
    QCOMPARE(snapshot["phonemes"].toArray(), mixed);
    QCOMPARE(snapshot["phoneme_offset_source"].toString(), QStringLiteral("none"));
    QCOMPARE(runtime.documentVersion().revision, version.revision + 1);
    edit["base_revision"] = qint64(runtime.documentVersion().revision);
    edit["phonemes"] = symbols;
    QVERIFY(registry.invoke("notes.set_phonemes", edit));
    const auto automatic = registry.invoke("notes.list", query);
    QVERIFY(automatic);
    QCOMPARE(automatic.get()["notes"].toArray().first().toObject()["phonemes"].toArray(), inferred);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto undone = registry.invoke("notes.list", query);
    QVERIFY(undone);
    QCOMPARE(undone.get()["notes"].toArray().first().toObject(), snapshot);

    QVERIFY(QFile::remove(rules));
    const auto beforeRetry = runtime.documentVersion();
    QVERIFY(registry.invoke("notes.insert", insert));
    QCOMPARE(runtime.documentVersion(), beforeRetry);
    edit["base_revision"] = qint64(beforeRetry.revision);
    QVERIFY(!registry.invoke("notes.set_phonemes", edit));
    QCOMPARE(runtime.documentVersion(), beforeRetry);
}

void AutomationProtocolTests::syllabifiedPhonemesKeepSuppliedTimingAcrossLanguages() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto json = dir.filePath("cmn.json");
    const auto lua = dir.filePath("eng.lua");
    QVERIFY(writeFile(json, R"({"phonemeTypes":{"m":"C","a":"V"},
        "rules":[{"pattern":["C","V"],"onsets":[1]}]})"));
    QVERIFY(writeFile(lua, R"(function markonset(phones)
        return {phones[1] == "n" and #phones == 1}
    end)"));
    auto track = lyricTrack();
    auto languages = track.singerInfo.languages();
    languages[0].setOnsetMode("rule");
    languages[0].setOnsetFile(json);
    languages[1].setOnsetMode("custom");
    languages[1].setOnsetFile(lua);
    track.singerInfo.setLanguages(languages);
    track.clips.first().notes.clear();
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    const QJsonObject query{
        {"document_id", runtime.documentVersion().documentId.toString()},
        {"clip_id",     clip.value()                                   }
    };
    auto insert = commandArguments(runtime.documentVersion());
    insert["clip_id"] = clip.value();
    const QJsonArray symbols{
        QJsonObject{{"symbol", "m"}, {"offset", 0}},
        QJsonObject{{"symbol", "a"}, {"offset", 50}},
        QJsonObject{{"symbol", "n"}, {"language", "eng"}, {"offset", 300}}
    };
    insert["notes"] = QJsonArray{
        QJsonObject{{"local_start", 0},
                    {"length", 240},
                    {"key_index", 60},
                    {"lyric", "man"},
                    {"phonemes", symbols}},
        QJsonObject{{"local_start", 240}, {"length", 240}, {"key_index", 61}, {"lyric", "+"}}
    };
    const auto inserted = registry.invoke("notes.insert", insert);
    QVERIFY2(inserted, qPrintable(errorMessage(inserted)));
    const auto listed = registry.invoke("notes.list", query);
    QVERIFY(listed);
    const auto notes = listed.get()["notes"].toArray();
    QCOMPARE(notes.last().toObject()["phoneme_source"].toString(), QStringLiteral("none"));
    const auto root = notes.first().toObject();
    const QJsonArray expected{
        QJsonObject{{"symbol", "m"}, {"language", "cmn"}, {"onset", false}, {"offset", 0}  },
        QJsonObject{{"symbol", "a"}, {"language", "cmn"}, {"onset", true},  {"offset", 50} },
        QJsonObject{{"symbol", "n"}, {"language", "eng"}, {"onset", true},  {"offset", 300}}
    };
    QCOMPARE(root["phonemes"].toArray(), expected);
    const auto version = runtime.documentVersion();
    auto edit = commandArguments(version);
    edit["clip_id"] = clip.value();
    edit["note_id"] = root["note_id"];
    edit["phonemes"] = expected;
    const auto rejected = registry.invoke("notes.set_phonemes", edit);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, AutomationErrorCode::InvalidArgument);
    QCOMPARE(runtime.documentVersion(), version);
    const QJsonArray changed{
        QJsonObject{{"symbol", "b"}, {"language", "cmn"}, {"onset", true}},
        QJsonObject{{"symbol", "a"}, {"language", "cmn"}, {"onset", false}},
        QJsonObject{{"symbol", "n"}, {"language", "eng"}, {"onset", true}}
    };
    edit["phonemes"] = changed;
    QVERIFY(registry.invoke("notes.set_phonemes", edit));
    const auto after = registry.invoke("notes.list", query);
    QVERIFY(after);
    QCOMPARE(after.get()["notes"].toArray().first().toObject()["phonemes"].toArray(), changed);
    auto timing = commandArguments(runtime.documentVersion());
    timing["clip_id"] = clip.value();
    timing["note_id"] = root["note_id"];
    timing["offsets"] = QJsonArray{0, 70, 310};
    QVERIFY(registry.invoke("notes.set_phoneme_offsets", timing));
    const auto retimed = registry.invoke("notes.list", query);
    QVERIFY(retimed);
    const auto result = retimed.get()["notes"].toArray().first().toObject();
    QCOMPARE(result["phoneme_offset_source"].toString(), QStringLiteral("edited"));
    QCOMPARE(result["phonemes"].toArray().last().toObject()["offset"].toInt(), 310);
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto untimed = registry.invoke("notes.list", query);
    QVERIFY(untimed);
    QCOMPARE(untimed.get()["notes"].toArray(), after.get()["notes"].toArray());
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    const auto restored = registry.invoke("notes.list", query);
    QVERIFY(restored);
    QCOMPARE(restored.get()["notes"].toArray(), notes);
}

void AutomationProtocolTests::phonemeEditsRequireResolvableMetadataAndValidTiming() {
    RegistryFixture fixture;
    auto &runtime = fixture.runtime;
    auto track = lyricTrack();
    track.singerInfo = {};
    track.clips.first().notes.first().language.clear();
    QVERIFY(runtime.project().insertTrack(commandContext(runtime), 0, track));
    const auto version = runtime.documentVersion();
    const auto project = runtime.project().getProject(version.documentId);
    QVERIFY(project);
    const auto clip = project.get().tracks.first().clips.first().id;
    const auto notes = runtime.notes().getNotes(version.documentId, clip);
    QVERIFY(notes && !notes.get().isEmpty());
    PublicAutomationRegistry registry(runtime, fixture.access, fixture.fileGuard,
                                      fixture.admission);
    auto edit = commandArguments(version);
    edit["clip_id"] = clip.value();
    edit["note_id"] = notes.get().first().id.value();
    const QJsonObject last{
        {"symbol",   "a"  },
        {"language", "cmn"},
        {"onset",    true }
    };
    const auto model = TestSupport::projectSnapshot(fixture.runtimeFixture.model());
    const auto *undo = fixture.runtimeFixture.history()->nextUndoEntry();
    const QList<QJsonArray> invalid{
        {},
        {QJsonObject{{"symbol", "a"}, {"onset", true}}},
        {QJsonObject{{"symbol", "a"}, {"language", "cmn"}}},
        {QJsonObject{{"symbol", "  "}, {"language", "cmn"}, {"onset", true}}},
        {QJsonObject{{"symbol", "a"}, {"language", "cmn"}, {"onset", false}}},
    };
    for (const auto &sequence : invalid) {
        edit["phonemes"] = sequence;
        const auto result = registry.invoke("notes.set_phonemes", edit);
        QVERIFY(!result);
        QCOMPARE(result.getError().code, AutomationErrorCode::InvalidArgument);
        QCOMPARE(runtime.documentVersion(), version);
        QCOMPARE(TestSupport::projectSnapshot(fixture.runtimeFixture.model()), model);
        QCOMPARE(fixture.runtimeFixture.history()->nextUndoEntry(), undo);
    }
    edit["phonemes"] = QJsonArray{last};
    const auto explicitEdit = registry.invoke("notes.set_phonemes", edit);
    QVERIFY2(explicitEdit, qPrintable(errorMessage(explicitEdit)));
}

void AutomationProtocolTests::phonemeToolsRequireCompatibleSchemas() {
    for (const auto &name : {"notes.insert", "notes.list", "notes.set_phonemes"}) {
        const auto *tool = AutomationWire::findPublicTool(name);
        QVERIFY(tool);
        QVERIFY(tool->minimumToolsetVersion >= 3);
    }
    const auto *replace = AutomationWire::findPublicTool("notes.set_phonemes");
    QJsonObject input{
        {"document_id",   QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"base_revision", 0                                                 },
        {"clip_id",       1                                                 },
        {"note_id",       2                                                 },
        {"phonemes",      QJsonArray{QJsonObject{{"symbol", "a"}}}          }
    };
    QVERIFY(AutomationWire::validateJsonValue(input, replace->inputSchema).valid());
    input["phonemes"] = QJsonArray{
        QJsonObject{{"symbol", "a"}, {"onset", 1}}
    };
    QVERIFY(!AutomationWire::validateJsonValue(input, replace->inputSchema).valid());
    input["phonemes"] = QJsonArray{QJsonObject{{"symbol", "a"}, {"unknown", true}}};
    QVERIFY(!AutomationWire::validateJsonValue(input, replace->inputSchema).valid());
    input.remove("phonemes");
    input["names"] = QJsonArray{"a"};
    QVERIFY(!AutomationWire::validateJsonValue(input, replace->inputSchema).valid());
}
