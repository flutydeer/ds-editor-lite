#include "tst_application_workflows.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/AppOptionsAutomationAdapter.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Bootstrap/AppDataPaths.h"
#include "Bootstrap/AppEnvironment.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/ClipboardDataModel/ClipsInfo.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Inference/InferController.h"
#include "Modules/Inference/InferControllerHelper.h"
#include "Modules/Inference/Utils/DmlGpuUtils.h"
#include "Modules/Inference/InferEngine.h"
#include "Modules/Inference/InferPipeline.h"
#include "Modules/Inference/States/UpdateVarianceState.h"
#include "Modules/Inference/States/PlaybackReadyState.h"
#include "Modules/Inference/Utils/InferenceApplyGate.h"
#include "Modules/FillLyric/Utils/TextTagger.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include "../TestSupport/ProcessFixture.h"
#include "../TestSupport/RuntimeResourcesFixture.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/FileWriteBlocker.h"

#include <TalcsDevice/AbstractOutputContext.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsFormat/AudioFormatIO.h>
#include <TalcsCore/MixerAudioSource.h>

#include <QtTest/QTest>
#include <QSignalSpy>
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalBlocker>
#include <QPointer>
#include <QTimer>
#include <QJsonArray>
#include <QTimeZone>

#include <algorithm>
#include <memory>
#include <atomic>

namespace {
    using InferenceApplyGate::Decision;

    void addInferenceStages() {
        QTest::addColumn<QString>("stage");
        QTest::newRow("duration") << QStringLiteral("duration");
        QTest::newRow("pitch") << QStringLiteral("pitch");
        QTest::newRow("variance") << QStringLiteral("variance");
        QTest::newRow("acoustic") << QStringLiteral("acoustic");
    }

    InferenceTaskContext captureTask(const QString &stage, const InferPiece &piece) {
        const auto singer = piece.clip->singerIdentifier();
        // Construct the same task snapshot used by completion handlers without scheduling it.
        if (stage == QStringLiteral("duration")) {
            const InferDurationTask task(InferControllerHelper::buildInferDurInput(piece, singer));
            return task.inferenceContext();
        }
        if (stage == QStringLiteral("pitch")) {
            const InferPitchTask task(InferControllerHelper::buildInferPitchInput(piece, singer));
            return task.inferenceContext();
        }
        if (stage == QStringLiteral("variance")) {
            const InferVarianceTask task(
                InferControllerHelper::buildInferVarianceInput(piece, singer));
            return task.inferenceContext();
        }
        const InferAcousticTask task(InferControllerHelper::buildInferAcousticInput(piece, singer));
        return task.inferenceContext();
    }

    Automation::TrackDraftDto trackDraft(const QString &name) {
        Automation::NoteDraftDto note;
        note.localStart = 480;
        note.length = 480;
        note.keyIndex = 60;
        note.lyric = QStringLiteral("a");
        note.language = QStringLiteral("eng");
        PhonemeName phoneme;
        phoneme.language = QStringLiteral("eng");
        phoneme.name = QStringLiteral("a");
        note.phonemes.nameSeq.original = {phoneme};
        note.phonemes.offsetSeq.original = {0};

        Automation::ClipDraftDto clip;
        clip.properties.name = name;
        clip.properties.length = 1920;
        clip.properties.clipLen = 1920;
        clip.notes = {note};

        Automation::TrackDraftDto track;
        track.name = name;
        track.clips = {clip};
        return track;
    }
}

void ApplicationWorkflowTests::initTestCase() {
    QVERIFY(dataRoot.isValid());
    previousDataRoot = qgetenv("DSEL_TEST_DATA_ROOT");
    qputenv("DSEL_TEST_DATA_ROOT", dataRoot.path().toUtf8());
    dataRootInstalled = true;
    QVERIFY(TestSupport::initializeApplicationResources());
    QCOMPARE(AppDataPaths::testRoot(), QDir::cleanPath(dataRoot.path()));
    AppEnvironment::postInit(AppHostMode::Headless);

    auto options = std::make_unique<AppOptions>();
    QVERIFY(QDir::cleanPath(options->configPath()).startsWith(dataRoot.path() + '/'));
    const auto voicebankRoot = TestSupport::voicebankRoot();
    QVERIFY2(QDir::isAbsolutePath(voicebankRoot) && QFileInfo(voicebankRoot).isDir(),
             qPrintable(QStringLiteral("Voicebank fixture is unavailable: %1").arg(voicebankRoot)));
    options->general()->packageSearchPaths = {voicebankRoot};
    options->general()->defaultSingingLanguage = QStringLiteral("eng");
    options->inference()->autoStartInfer = false;
    options->inference()->executionProvider = QStringLiteral("CPU");
    options->inference()->cacheDirectory = dataRoot.filePath(QStringLiteral("cache"));
    context = std::make_unique<AppContext>(std::move(options), AppHostMode::Headless);
    if (auto *device = AudioSystem::outputSystem()->context()->device()) {
        device->stop();
        device->close();
        QVERIFY(!device->isOpen());
    }
    AudioContext::instance()->preMixer()->close();
    packageManager->initialize(context->m_appOptions->general()->packageSearchPaths);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
}

void ApplicationWorkflowTests::init() {
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {trackDraft(QStringLiteral("Target")),
                       trackDraft(QStringLiteral("Other track"))};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    const auto *track = context->m_appModel->tracks().first();
    trackId = Automation::TrackId(track->id());
    clip = dynamic_cast<SingingClip *>(*track->clips().begin());
    otherClip = dynamic_cast<SingingClip *>(*context->m_appModel->tracks().last()->clips().begin());
    QVERIFY(clip);
    QVERIFY(otherClip);
    clip->reSegment(context->m_appModel->timeline());
    QCOMPARE(clip->pieces().size(), 1);
    piece = clip->pieces().first();
    QCOMPARE(piece->notes.size(), 1);
    note = piece->notes.first();
    QVERIFY(!editSessionManager->hasActiveTransaction());
}

void ApplicationWorkflowTests::changedTargetInputDropsResult_data() {
    addInferenceStages();
}

void ApplicationWorkflowTests::presetTimestampsWithoutOffsetsUseUtc() {
    auto *general = context->m_appOptions->general();
    const auto original = general->speakerMixPresets;
    const auto restore = qScopeGuard([&] { general->speakerMixPresets = original; });
    const auto services =
        Automation::createAppOptionsPresetAutomationServices(context->m_appOptions);
    for (const auto &suffix : {QString(), QStringLiteral("Z"), QStringLiteral("+08:00")}) {
        const auto timestamp = QStringLiteral("2026-10-11T12:00:00.000") + suffix;
        general->speakerMixPresets = QJsonObject{
            {"schemaVersion", 1},
            {"presets", QJsonArray{QJsonObject{
                {"id", "timestamp-fixture"}, {"name", "UTC fallback"},
                {"packageId", "ci-fixture"}, {"singerId", "fixture"},
                {"packageVersion", "1.0.0"}, {"createdAt", timestamp},
                {"updatedAt", timestamp}}}}
        };
        const auto presets = services.speakerMixPresets();
        QCOMPARE(presets.size(), 1);
        const auto expected = QDateTime(QDate(2026, 10, 11),
                                       QTime(suffix == QStringLiteral("+08:00") ? 4 : 12, 0),
                                       QTimeZone::UTC);
        QCOMPARE(presets.first().createdAt.toUTC(), expected);
        QCOMPARE(presets.first().updatedAt.toUTC(), expected);
        if (suffix.isEmpty())
            QCOMPARE(presets.first().createdAt.timeSpec(), Qt::UTC);
    }
}

void ApplicationWorkflowTests::speakerMixPresetPersistsThroughTheProductionStore() {
    using Store = SpeakerMixPresetStore;
    const SpeakerInfo clear("clear", "Clear");
    const SpeakerInfo soft("soft", "Soft");
    const SingerInfo singer({"fixture", "ci-fixture", QVersionNumber(1, 0, 0)}, "Fixture",
                            {clear, soft});
    SpeakerMixPreset draft;
    draft.name = QStringLiteral("Mixed voice");
    draft.packageId = singer.identifier().packageId;
    draft.singerId = singer.identifier().singerId;
    draft.packageVersion = singer.identifier().packageVersion;
    draft.sources = {{clear}, {soft}};
    draft.fixedWeights = {0.3};
    const auto saved = Store::savePreset(draft);
    QVERIFY(saved);
    const auto cleanup = qScopeGuard([&] { Store::deletePreset(saved->id); });
    QVERIFY(!saved->id.isEmpty());
    QVERIFY(Store::findPreset(saved->id));
    QVERIFY(Store::presetNameExists(singer, draft.name));
    QVERIFY(!Store::presetNameExists(singer, draft.name, saved->id));
    const auto data = Store::speakerMixDataFromPreset(*saved, singer);
    QCOMPARE(data.sources.size(), 2);
    QCOMPARE(data.fixedWeights, QVector<double>{0.3});
    QVERIFY(Store::speakerMixDataMatchesPreset(*saved, singer, data));
    QVERIFY(Store::sourcePresetForData(singer, data));
    auto edited = data;
    edited.fixedWeights = {0.7};
    QVERIFY(!Store::speakerMixDataMatchesPreset(*saved, singer, edited));

    auto renamed = *saved;
    renamed.name = QStringLiteral("Soft blend");
    renamed.fixedWeights = {0.1};
    QVERIFY(Store::savePreset(renamed));
    QVERIFY(!Store::findPresetByName(singer, draft.name));
    QVERIFY(Store::findPresetByName(singer, renamed.name));
    AppOptions reopened;
    const auto services = Automation::createAppOptionsPresetAutomationServices(&reopened);
    const auto persisted = services.speakerMixPresets();
    const auto it = std::find_if(persisted.cbegin(), persisted.cend(),
                                 [&](const auto &preset) { return preset.id == saved->id; });
    QVERIFY(it != persisted.cend());
    QCOMPARE(it->name, renamed.name);
    QCOMPARE(it->fixedWeights, QVector<double>{0.1});
    QVERIFY(Store::deletePreset(saved->id));
    QVERIFY(!Store::findPreset(saved->id));
    AppOptions afterDeletion;
    const auto remaining =
        Automation::createAppOptionsPresetAutomationServices(&afterDeletion).speakerMixPresets();
    QVERIFY(std::none_of(remaining.cbegin(), remaining.cend(),
                         [&](const auto &preset) { return preset.id == saved->id; }));
}

void ApplicationWorkflowTests::publicSpeakerMixPresetsResolveAndPreserveAppliedVoices() {
    prepareVoicebankTarget();
    if (QTest::currentTestFailed())
        return;
    const auto singer = clip->singerInfo();
    if (singer.speakers().size() < 2)
        QSKIP("The configured voicebank needs two speakers for preset blending");
    const auto first = singer.speakers().at(0).id();
    const auto second = singer.speakers().at(1).id();
    const QJsonObject singerRef{
        {"package_id",      singer.packageId()                },
        {"package_version", singer.packageVersion().toString()},
        {"singer_id",       singer.singerId()                 }
    };
    const auto sources = [&](double weight) {
        return QJsonArray{
            QJsonObject{{"speaker", QJsonObject{{"speaker_id", first}}},  {"weight", weight}},
            QJsonObject{{"speaker", QJsonObject{{"speaker_id", second}}},
                        {"weight", 1.0 - weight}                                            }
        };
    };
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L2);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    Automation::PublicAutomationRegistry registry(
        runtime(), access, fileGuard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    const auto invoke = [&](const QString &name, const QJsonObject &arguments) {
        return registry.invoke(name, arguments,
                               {.clientId = QStringLiteral("voice-preset-client"),
                                .source = Automation::InvocationSource::PublicJsonRpc});
    };
    const auto beforeCatalog = runtime().documentVersion();
    QJsonObject preset{
        {"name",    "Wire blend" },
        {"singer",  singerRef    },
        {"sources", sources(0.25)}
    };
    const auto saved = invoke(QStringLiteral("speaker_mix.presets.save"), {
                                                                              {"preset", preset}
    });
    QVERIFY2(saved, qPrintable(saved ? QString() : saved.getError().message));
    const auto id = saved.get().value("preset").toObject().value("preset_id").toString();
    QVERIFY(!id.isEmpty());
    const auto cleanup = qScopeGuard([&] {
        if (SpeakerMixPresetStore::findPreset(id))
            SpeakerMixPresetStore::deletePreset(id);
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    });
    const auto listed =
        invoke(QStringLiteral("speaker_mix.presets.list"), {
                                                               {"singer", singerRef}
    });
    QVERIFY2(listed, qPrintable(listed ? QString() : listed.getError().message));
    QJsonObject returned;
    for (const auto value : listed.get().value("presets").toArray()) {
        if (value.toObject().value("preset_id").toString() == id)
            returned = value.toObject();
    }
    QCOMPARE(returned.value("name").toString(), QStringLiteral("Wire blend"));
    const auto listedSources = returned.value("sources").toArray();
    QCOMPARE(listedSources.size(), 2);
    QCOMPARE(listedSources.first().toObject().value("weight").toDouble(), 0.25);
    preset.insert(QStringLiteral("preset_id"), id);
    preset.insert(QStringLiteral("name"), QStringLiteral("Updated wire blend"));
    preset.insert(QStringLiteral("sources"), sources(0.7));
    const auto updated =
        invoke(QStringLiteral("speaker_mix.presets.save"), {
                                                               {"preset", preset}
    });
    QVERIFY2(updated, qPrintable(updated ? QString() : updated.getError().message));
    QCOMPARE(updated.get().value("preset").toObject().value("preset_id").toString(), id);
    const auto stored = SpeakerMixPresetStore::findPreset(id);
    QVERIFY(stored);
    QCOMPARE(stored->name, QStringLiteral("Updated wire blend"));
    QCOMPARE(stored->fixedWeights, QVector<double>{0.7});
    QCOMPARE(runtime().documentVersion(), beforeCatalog);
    const auto storedPresets = runtime().presets().getSpeakerMixPresets();
    QVERIFY(storedPresets);
    {
        QTemporaryDir emptyCatalog;
        QVERIFY(emptyCatalog.isValid());
        const auto originalPaths = context->m_appOptions->general()->packageSearchPaths;
        const auto restoreCatalog = qScopeGuard([&] {
            const auto restored = packageManager->refreshInstalledPackages(originalPaths);
            QVERIFY2(restored, qPrintable(restored ? QString{} : restored.getError().message));
            QTRY_COMPARE(clip->singerInfo().resolutionState(), ResolutionState::Resolved);
            QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        });
        const auto unavailable = packageManager->refreshInstalledPackages({emptyCatalog.path()});
        QVERIFY2(unavailable, qPrintable(unavailable ? QString{} : unavailable.getError().message));
        QVERIFY(unavailable.get().successfulPackages.isEmpty());
        QTRY_COMPARE(clip->singerInfo().resolutionState(), ResolutionState::Missing);
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QVERIFY(packageManager->findSingerByIdentifier(singer.identifier()).isEmpty());
        const auto unavailableVersion = runtime().documentVersion();
        const auto unavailableProject = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *unavailableUndo = historyManager->nextUndoEntry();
        const auto rejected =
            invoke(QStringLiteral("speaker_mix.presets.save"), {
                                                                   {"preset", preset}
        });
        QVERIFY(!rejected);
        QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::InvalidArgument);
        const auto retainedPresets = runtime().presets().getSpeakerMixPresets();
        QVERIFY(retainedPresets);
        QCOMPARE(retainedPresets.get(), storedPresets.get());
        QCOMPARE(runtime().documentVersion(), unavailableVersion);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), unavailableProject);
        QCOMPARE(historyManager->nextUndoEntry(), unavailableUndo);
    }
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
    const auto restoredVersion = runtime().documentVersion();
    const auto *restoredUndo = historyManager->nextUndoEntry();
    const auto recovered =
        invoke(QStringLiteral("speaker_mix.presets.save"), {
                                                               {"preset", preset}
    });
    QVERIFY2(recovered, qPrintable(recovered ? QString{} : recovered.getError().message));
    QCOMPARE(recovered.get().value("preset").toObject().value("preset_id").toString(), id);
    const auto recoveredPreset = SpeakerMixPresetStore::findPreset(id);
    QVERIFY(recoveredPreset);
    QCOMPARE(recoveredPreset->name, stored->name);
    QCOMPARE(recoveredPreset->fixedWeights, stored->fixedWeights);
    QCOMPARE(runtime().documentVersion(), restoredVersion);
    QCOMPARE(historyManager->nextUndoEntry(), restoredUndo);
    QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(clip), 15000);
    historyManager->reset();
    const Automation::SpeakerMixTargetDto target{Automation::SpeakerMixTargetKind::Clip,
                                                 clip->id()};
    const auto baseline = runtime().parameters().getSpeakerMix(beforeCatalog.documentId, target);
    QVERIFY(baseline);
    const auto applyTo = [&](const QJsonObject &destination) {
        const auto version = runtime().documentVersion();
        return invoke(QStringLiteral("speaker_mix.presets.apply"),
                      {
                          {"document_id",       version.documentId.toString()        },
                          {"expected_revision", static_cast<qint64>(version.revision)},
                          {"preset_id",         id                                   },
                          {"target",            destination                          },
        });
    };
    const auto apply = [&] {
        return applyTo(QJsonObject{
            {"type", "clip"    },
            {"id",   clip->id()}
        });
    };
    const auto beforeTrackApply = runtime().documentVersion();
    const auto beforeTrackModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto trackApplied = applyTo(QJsonObject{
        {"type", "track"        },
        {"id",   trackId.value()}
    });
    QVERIFY2(trackApplied, qPrintable(trackApplied ? QString{} : trackApplied.getError().message));
    QCOMPARE(runtime().documentVersion().revision, beforeTrackApply.revision + 1);
    const auto trackMix = runtime().parameters().getSpeakerMix(
        beforeTrackApply.documentId, {Automation::SpeakerMixTargetKind::Track, trackId.value()});
    QVERIFY(trackMix);
    QCOMPARE(trackMix.get().mix.sourcePresetId, id);
    QCOMPARE(trackMix.get().mix.fixedWeights, QVector<double>{0.7});
    const auto independent =
        runtime().parameters().getSpeakerMix(beforeTrackApply.documentId, target);
    QVERIFY(independent);
    QVERIFY(!independent.get().inherited);
    QCOMPARE(independent.get().singer, baseline.get().singer);
    QCOMPARE(independent.get().speaker, baseline.get().speaker);
    QCOMPARE(independent.get().mix, baseline.get().mix);
    const auto inheritVersion = runtime().documentVersion();
    const auto inherited =
        invoke(QStringLiteral("clips.use_track_voice"),
               {
                   {"document_id",       inheritVersion.documentId.toString()        },
                   {"expected_revision", static_cast<qint64>(inheritVersion.revision)},
                   {"clip_id",           clip->id()                                  },
    });
    QVERIFY2(inherited, qPrintable(inherited ? QString{} : inherited.getError().message));
    QCOMPARE(inherited.get().value("previous").toObject().value("revision").toInteger(),
             qint64(inheritVersion.revision));
    // Voice changes can also invalidate persisted inference curves.
    QVERIFY(runtime().documentVersion().revision > inheritVersion.revision);
    QCOMPARE(inherited.get().value("current").toObject().value("revision").toInteger(),
             qint64(runtime().documentVersion().revision));
    QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(clip), 15000);
    const auto following =
        runtime().parameters().getSpeakerMix(beforeTrackApply.documentId, target);
    QVERIFY(following);
    QVERIFY(following.get().inherited);
    QCOMPARE(following.get().singer, trackMix.get().singer);
    QCOMPARE(following.get().mix, trackMix.get().mix);
    QVERIFY(runtime().history().undo(commandContext()));
    const auto restoredIndependent =
        runtime().parameters().getSpeakerMix(beforeTrackApply.documentId, target);
    QVERIFY(restoredIndependent);
    QVERIFY(!restoredIndependent.get().inherited);
    QCOMPARE(restoredIndependent.get().mix, baseline.get().mix);
    QVERIFY(runtime().history().undo(commandContext()));
    QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(clip), 15000);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeTrackModel);
    QVERIFY(!historyManager->canUndo());
    const auto applied = apply();
    QVERIFY2(applied, qPrintable(applied ? QString() : applied.getError().message));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto mix =
        runtime().parameters().getSpeakerMix(runtime().documentVersion().documentId, target);
    QVERIFY(mix);
    QCOMPARE(mix.get().mix.mode, SpeakerMixModel::SingerSourceMode::FixedMix);
    QCOMPARE(mix.get().mix.sources.size(), 2);
    QCOMPARE(mix.get().mix.sources.first().speaker.id(), first);
    QCOMPARE(mix.get().mix.sources.last().speaker.id(), second);
    QCOMPARE(mix.get().mix.fixedWeights, QVector<double>{0.7});
    QCOMPARE(mix.get().mix.sourcePresetId, id);
    const auto appliedVersion = runtime().documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    const auto readPublicMix = [&] {
        return invoke(QStringLiteral("speaker_mix.get"),
                      {
                          {"document_id", runtime().documentVersion().documentId.toString()},
                          {"target",      QJsonObject{{"type", "clip"}, {"id", clip->id()}}}
        });
    };
    const auto queried = readPublicMix();
    QVERIFY2(queried, qPrintable(queried ? QString{} : queried.getError().message));
    const auto sourcePreset =
        queried.get().value("snapshot").toObject().value("source_preset").toObject();
    QCOMPARE(sourcePreset.value("preset_id").toString(), id);
    QCOMPARE(sourcePreset.value("name").toString(), stored->name);
    QVERIFY(!sourcePreset.value("dirty").toBool(true));
    QCOMPARE(runtime().documentVersion(), appliedVersion);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    const auto removed =
        invoke(QStringLiteral("speaker_mix.presets.delete"), {
                                                                 {"preset_id", id}
    });
    QVERIFY2(removed, qPrintable(removed ? QString() : removed.getError().message));
    QVERIFY(!SpeakerMixPresetStore::findPreset(id));
    const auto stale = apply();
    QVERIFY(!stale);
    QCOMPARE(stale.getError().code, Automation::AutomationErrorCode::NotFound);
    QCOMPARE(runtime().documentVersion(), appliedVersion);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    const auto retained = runtime().parameters().getSpeakerMix(appliedVersion.documentId, target);
    QVERIFY(retained);
    QCOMPARE(retained.get().mix.fixedWeights, mix.get().mix.fixedWeights);
    QVERIFY(runtime().history().undo(commandContext()));
    const auto undone =
        runtime().parameters().getSpeakerMix(runtime().documentVersion().documentId, target);
    QVERIFY(undone);
    QCOMPARE(undone.get().mix.mode, baseline.get().mix.mode);
    QCOMPARE(undone.get().speaker.id(), baseline.get().speaker.id());
    const auto undoneQuery = readPublicMix();
    QVERIFY(undoneQuery);
    QVERIFY(undoneQuery.get().value("snapshot").toObject().value("source_preset").isNull());
    QVERIFY(!historyManager->canUndo());
}

void ApplicationWorkflowTests::lyricRulesUseTheProductionRuntimeAndPersistence_data() {
    QTest::addColumn<bool>("tagger");
    QTest::newRow("splitter") << false;
    QTest::newRow("tagger") << true;
}

void ApplicationWorkflowTests::lyricRulesUseTheProductionRuntimeAndPersistence() {
    QFETCH(bool, tagger);
    auto &settings = runtime().settings();
    Automation::LyricRuleDraftDto draft;
    draft.kind = tagger ? Automation::LyricRuleKind::Tagger : Automation::LyricRuleKind::Splitter;
    draft.name = QStringLiteral("Fixture lyric override");
    draft.position = 0;
    if (tagger) {
        draft.language = QStringLiteral("cmn");
        draft.entries = {
            {.type = QStringLiteral("array"),
             .value = {QStringLiteral("fixtureword")},
             .tag = QStringLiteral("word")}
        };
    } else {
        draft.regexes = {QStringLiteral("(fixture)")};
    }
    const auto created = settings.createLyricRule({}, draft);
    QVERIFY2(created, qPrintable(created ? QString{} : created.getError().message));
    const auto id = created.get().rule.ruleId;
    const auto cleanup = qScopeGuard([&] { settings.deleteLyricRule({}, id); });
    const auto preview = settings.testLyricRules(QStringLiteral("fixtureword"));
    QVERIFY(preview);
    const QStringList words = tagger
                                  ? QStringList{QStringLiteral("fixtureword")}
                                  : QStringList{QStringLiteral("fixture"), QStringLiteral("word")};
    QCOMPARE(preview.get().splitTokens, words);
    QCOMPARE(preview.get().taggedTokens.size(), words.size());
    for (qsizetype index = 0; index < words.size(); ++index) {
        QCOMPARE(preview.get().taggedTokens.at(index).lyric, words.at(index));
        QCOMPARE(preview.get().taggedTokens.at(index).language,
                 tagger ? QStringLiteral("cmn") : QStringLiteral("eng"));
    }

    const auto before = runtime().documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    const auto beforeSettings = settings.getSettings();
    const auto beforeRules = settings.listLyricRules();
    QVERIFY(beforeSettings);
    QVERIFY(beforeRules);
    const auto moveTarget =
        static_cast<int>(std::count_if(beforeRules.get().cbegin(), beforeRules.get().cend(),
                                       [&](const auto &rule) { return rule.kind == draft.kind; })) -
        1;
    QVERIFY(moveTarget > 0);
    QCOMPARE(created.get().rule.order, 0);
    Automation::LyricRulePatchDto patch{.name = QStringLiteral("Renamed rule")};
    if (tagger)
        patch.language = QStringLiteral("jpn");
    else
        patch.regexes = QStringList{QStringLiteral("(fixtureword)")};
    const auto config = appOptions->configPath();
    TestSupport::FileWriteBlocker writeFailure(config);
    QVERIFY(writeFailure.block());
    const auto rejected = settings.updateLyricRule({}, id, patch);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::IoError);
    const auto rejectedDisable = settings.setLyricRuleEnabled({}, id, false);
    QVERIFY(!rejectedDisable);
    QCOMPARE(rejectedDisable.getError().code, Automation::AutomationErrorCode::IoError);
    const auto rejectedMove = settings.moveLyricRule({}, id, moveTarget);
    QVERIFY(!rejectedMove);
    QCOMPARE(rejectedMove.getError().code, Automation::AutomationErrorCode::IoError);
    const auto rejectedDelete = settings.deleteLyricRule({}, id);
    QVERIFY(!rejectedDelete);
    QCOMPARE(rejectedDelete.getError().code, Automation::AutomationErrorCode::IoError);
    const auto retainedSettings = settings.getSettings();
    const auto retainedRules = settings.listLyricRules();
    QVERIFY(retainedSettings);
    QVERIFY(retainedRules);
    QCOMPARE(retainedSettings.get().fillLyric, beforeSettings.get().fillLyric);
    QCOMPARE(retainedRules.get(), beforeRules.get());
    const auto retainedPreview = settings.testLyricRules(QStringLiteral("fixtureword"));
    QVERIFY(retainedPreview);
    QCOMPARE(retainedPreview.get(), preview.get());
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(writeFailure.restore());

    QVERIFY(settings.updateLyricRule({}, id, patch));
    const auto retriedPreview = settings.testLyricRules(QStringLiteral("fixtureword"));
    QVERIFY(retriedPreview);
    QCOMPARE(retriedPreview.get().splitTokens, QStringList{QStringLiteral("fixtureword")});
    QCOMPARE(retriedPreview.get().taggedTokens.size(), 1);
    QCOMPARE(retriedPreview.get().taggedTokens.first().lyric, QStringLiteral("fixtureword"));
    QCOMPARE(retriedPreview.get().taggedTokens.first().language,
             tagger ? QStringLiteral("jpn") : QStringLiteral("eng"));
    QVERIFY(settings.setLyricRuleEnabled({}, id, false));
    const auto disabledPreview = settings.testLyricRules(QStringLiteral("fixtureword"));
    QVERIFY(disabledPreview);
    QCOMPARE(disabledPreview.get().taggedTokens.size(), 1);
    QCOMPARE(disabledPreview.get().taggedTokens.first().language, QStringLiteral("eng"));
    const auto moved = settings.moveLyricRule({}, id, moveTarget);
    QVERIFY2(moved, qPrintable(moved ? QString{} : moved.getError().message));
    QVERIFY(moved.get().changed);
    QCOMPARE(moved.get().rule.order, moveTarget);
    AppOptions reopened;
    const auto rules = Automation::createAppOptionsAutomationServices(&reopened).lyricRules();
    const auto it = std::find_if(rules.cbegin(), rules.cend(),
                                 [&](const auto &rule) { return rule.ruleId == id; });
    QVERIFY(it != rules.cend());
    QCOMPARE(it->name, QStringLiteral("Renamed rule"));
    QCOMPARE(it->kind, draft.kind);
    QCOMPARE(it->order, moveTarget);
    if (tagger)
        QCOMPARE(it->language, QStringLiteral("jpn"));
    else
        QCOMPARE(it->regexes, *patch.regexes);
    QVERIFY(!it->enabled);
    QVERIFY(settings.deleteLyricRule({}, id));
    const auto remaining = settings.listLyricRules();
    QVERIFY(remaining);
    QVERIFY(std::none_of(remaining.get().cbegin(), remaining.get().cend(),
                         [&](const auto &rule) { return rule.ruleId == id; }));
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationWorkflowTests::cmnTaggerPinyinRuleMatchesTheRoutedSyllableTable() {
    // Mirrors the first column of wolf-lang-cmn's ds-zh-pinyin-lite.txt syllable table.
    const QString syllableTable = QStringLiteral(R"(a ai an ang ao ba bai ban bang bao be bei ben beng ber bi bia bian biang biao bie bin bing biong biu bo bong bou bu bua buai buan buang bui bun bv bve ca cai can cang cao ce cei cen ceng cer cha chai chan chang chao che chei chen cheng cher chi cho chong chou chu chua chuai chuan chuang chui chun chuo chv chyi ci co cong cou cu cua cuai cuan cuang cui cun cuo cv cyi da dai dan dang dao de dei den deng der di dia dian diang diao die din ding diong diu do dong dou du dua duai duan duang dui dun duo dv dve e ei en eng er fa fai fan fang fao fe fei fen feng fer fi fia fian fiang fiao fie fin fing fiong fiu fo fong fou fu fua fuai fuan fuang fui fun fv fve ga gai gan gang gao ge gei gen geng ger gi gia gian giang giao gie gin ging giong giu go gong gou gu gua guai guan guang gui gun guo gv gve ha hai han hang hao he hei hen heng her hi hia hian hiang hiao hie hin hing hiong hiu ho hong hou hu hua huai huan huang hui hun huo hv hve ji jia jian jiang jiao jie jin jing jiong jiu ju juan jue jun ka kai kan kang kao ke kei ken keng ker ki kia kian kiang kiao kie kin king kiong kiu ko kong kou ku kua kuai kuan kuang kui kun kuo kv kve la lai lan lang lao le lei len leng ler li lia lian liang liao lie lin ling liong liu lo long lou lu lua luai luan luang lui lun luo lv lve ma mai man mang mao me mei men meng mer mi mia mian miang miao mie min ming miong miu mo mong mou mu mua muai muan muang mui mun mv mve na nai nan nang nao ne nei nen neng ner ni nia nian niang niao nie nin ning niong niu no nong nou nu nua nuai nuan nuang nui nun nuo nv nve o ong ou pa pai pan pang pao pe pei pen peng per pi pia pian piang piao pie pin ping piong piu po pong pou pu pua puai puan puang pui pun pv pve qi qia qian qiang qiao qie qin qing qiong qiu qu quan que qun ra rai ran rang rao re rei ren reng rer ri ro rong rou ru rua ruai ruan ruang rui run ruo rv ryi sa sai san sang sao se sei sen seng ser sha shai shan shang shao she shei shen sheng sher shi sho shong shou shu shua shuai shuan shuang shui shun shuo shv shyi si so song sou su sua suai suan suang sui sun suo sv syi ta tai tan tang tao te tei ten teng ter ti tia tian tiang tiao tie tin ting tiong to tong tou tu tua tuai tuan tuang tui tun tuo tv tve wa wai wan wang wao we wei wen weng wer wi wo wong wou wu wyu xi xia xian xiang xiao xie xin xing xiong xiu xu xuan xue xun ya yai yan yang yao ye yei yi yin ying yo yong you yu yuan yue yun ywu za zai zan zang zao ze zei zen zeng zer zha zhai zhan zhang zhao zhe zhei zhen zheng zher zhi zho zhong zhou zhu zhua zhuai zhuan zhuang zhui zhun zhuo zhv zhyi zi zo zong zou zu zua zuai zuan zuang zui zun zuo zv zyi)");
    const QStringList syllables = syllableTable.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QCOMPARE(syllables.size(), 615);

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<size_t>(syllables.size()));
    for (const auto &syllable : syllables)
        inputs.push_back(syllable.toStdString());
    const auto tagged = FillLyric::TextTagger::tag(inputs);
    QCOMPARE(tagged.size(), inputs.size());
    for (size_t index = 0; index < tagged.size(); ++index) {
        const auto language = QString::fromStdString(tagged[index].language);
        const auto tag = QString::fromStdString(tagged[index].tag);
        QVERIFY2(language == QStringLiteral("cmn") && tag == QStringLiteral("pinyin"),
                 qPrintable(QStringLiteral("%1 was tagged %2/%3")
                                .arg(syllables.value(static_cast<qsizetype>(index)), language, tag)));
    }

    struct TagCase {
        const char *lyric;
        const char *language;
        const char *tag;
    };
    const TagCase cases[] = {
        {"xue", "cmn", "pinyin"},      {"yue", "cmn", "pinyin"},
        {"jue", "cmn", "pinyin"},      {"que", "cmn", "pinyin"},
        {"lv", "cmn", "pinyin"},       {"lve", "cmn", "pinyin"},
        {"xue3", "cmn", "pinyin"},     {"Xue", "cmn", "pinyin"},
        {"XUE5", "cmn", "pinyin"},     {"chyi", "cmn", "pinyin"},
        {"wyu", "cmn", "pinyin"},      {"zhiang", "eng", "latin"},
        {"v", "eng", "latin"},         {"xue6", "unknown", "unknown"},
        {"xue0", "unknown", "unknown"},
    };
    std::vector<std::string> variantInputs;
    for (const auto &item : cases)
        variantInputs.emplace_back(item.lyric);
    const auto variants = FillLyric::TextTagger::tag(variantInputs);
    QCOMPARE(variants.size(), std::size(cases));
    for (size_t index = 0; index < std::size(cases); ++index) {
        QCOMPARE(QString::fromStdString(variants[index].language),
                 QString::fromLatin1(cases[index].language));
        QCOMPARE(QString::fromStdString(variants[index].tag),
                 QString::fromLatin1(cases[index].tag));
    }
    // U+00FC (u-umlaut) is outside the routed table and must stay unknown.
    const auto umlaut = FillLyric::TextTagger::tag({std::string("\xC3\xBC")});
    QCOMPARE(umlaut.size(), size_t{1});
    QCOMPARE(QString::fromStdString(umlaut.front().language), QStringLiteral("unknown"));
}

void ApplicationWorkflowTests::settingsLanguageCandidatesIncludeBuiltinDefaults() {
    auto *general = context->m_appOptions->general();
    const auto originalLyrics = general->defaultLyrics;
    const auto originalLanguage = general->defaultSingingLanguage;
    const auto restore = qScopeGuard([&] {
        general->defaultLyrics = originalLyrics;
        general->defaultSingingLanguage = originalLanguage;
    });
    general->defaultLyrics = QMap<QString, QString>{{QStringLiteral("kor"), QStringLiteral("la")}};
    general->defaultSingingLanguage = QStringLiteral("fra");
    const auto result = runtime().settings().queryPublicSettings({QStringLiteral("singing")});
    QVERIFY2(result, qPrintable(result ? QString{} : result.getError().message));
    QVERIFY(result.get().singing);
    QStringList ids;
    for (const auto &candidate : result.get().singing->languageCandidates)
        ids.append(candidate.id);
    QCOMPARE(ids, (QStringList{QStringLiteral("cmn"), QStringLiteral("eng"),
                               QStringLiteral("fra"), QStringLiteral("jpn"),
                               QStringLiteral("kor"), QStringLiteral("yue")}));
}

void ApplicationWorkflowTests::unavailableInferenceProviderFallsBackAndExits() {
    TestSupport::ProcessFixture fixture(QStringLiteral("unavailable-inference-provider"));
    QVERIFY(fixture.isValid());
    auto &process = fixture.process(QStringLiteral("application"));
    process.start(QCoreApplication::applicationFilePath(),
                  {QStringLiteral("--unavailable-inference-provider")});
    QVERIFY2(process.waitForStarted(5000), qPrintable(process.errorString()));
    const auto finished = process.waitForFinished(10000);
    const auto diagnostics = QString::fromUtf8(TestSupport::readProcessStdout(process)) +
                             QString::fromUtf8(TestSupport::readProcessStderr(process));
    QVERIFY2(finished, qPrintable(diagnostics));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QVERIFY2(process.exitCode() == 0, qPrintable(diagnostics));
}

void ApplicationWorkflowTests::availableGpuSelectionInitializesAndExits() {
    const auto devices = DmlGpuUtils::getGpuList();
    if (devices.isEmpty())
        QSKIP("No usable DirectML device is available on this platform");
    const auto &device = devices.first();
    TestSupport::ProcessFixture fixture(QStringLiteral("selected-inference-device"));
    QVERIFY(fixture.isValid());
    auto &process = fixture.process(QStringLiteral("application"));
    process.start(QCoreApplication::applicationFilePath(),
                  {QStringLiteral("--selected-inference-device"), device.deviceId,
                   QString::number(device.index)});
    QVERIFY2(process.waitForStarted(5000), qPrintable(process.errorString()));
    const auto finished = process.waitForFinished(10000);
    const auto diagnostics = QString::fromUtf8(TestSupport::readProcessStdout(process)) +
                             QString::fromUtf8(TestSupport::readProcessStderr(process));
    QVERIFY2(finished, qPrintable(diagnostics));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QVERIFY2(process.exitCode() == 0, qPrintable(diagnostics));
    QVERIFY2(diagnostics.contains(QStringLiteral("Selecting GPU")), qPrintable(diagnostics));
    QVERIFY2(diagnostics.contains(QStringLiteral("Device ID: %1").arg(device.deviceId)),
             qPrintable(diagnostics));
}

void ApplicationWorkflowTests::changedTargetInputDropsResult() {
    QFETCH(QString, stage);
    const auto snapshot = captureTask(stage, *piece);
    QVERIFY(!snapshot.documentVersion.documentId.isNull());
    QVERIFY(!snapshot.inputSignature.isEmpty());
    QVERIFY(snapshot.taskId >= 0);
    InferenceTaskResolution resolution;
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution), Decision::Apply);
    QCOMPARE(resolution.clip, clip);
    QCOMPARE(resolution.piece, piece);
    QCOMPARE(resolution.notes, QList<Note *>({note}));

    // The semantic check must reject changed input even before revision bookkeeping advances.
    note->setKeyIndex(note->keyIndex() + 1);
    QCOMPARE(clip->inferenceRevision(), snapshot.clipRevision);
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution), Decision::Drop);
    QCOMPARE(resolution.dropReason, QStringLiteral("input-signature-mismatch"));
    QVERIFY(!resolution.clip);
    QVERIFY(!resolution.piece);
    QVERIFY(resolution.notes.isEmpty());
}

void ApplicationWorkflowTests::removedTargetDropsResult_data() {
    QTest::addColumn<bool>("replaceDocument");
    QTest::newRow("replace-document") << true;
    QTest::newRow("remove-clip") << false;
}

void ApplicationWorkflowTests::removedTargetDropsResult() {
    QFETCH(bool, replaceDocument);
    const auto snapshot = captureTask(QStringLiteral("acoustic"), *piece);
    InferenceTaskResolution resolution;
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution), Decision::Apply);
    if (replaceDocument) {
        QVERIFY(runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QVERIFY(runtime().documentVersion().documentId != snapshot.documentVersion.documentId);
    } else {
        QVERIFY(runtime().project().removeClips(commandContext(),
                                                {Automation::ClipId(snapshot.clipId)}));
        QVERIFY(!context->m_appModel->findClipById(snapshot.clipId));
    }
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution), Decision::Drop);
    QCOMPARE(resolution.dropReason, replaceDocument ? QStringLiteral("document-changed")
                                                    : QStringLiteral("clip-not-found"));
    QVERIFY(!resolution.clip);
    QVERIFY(!resolution.piece);
    QVERIFY(resolution.notes.isEmpty());
}

void ApplicationWorkflowTests::unchangedInputSurvivesRevisionDrift_data() {
    addInferenceStages();
}

void ApplicationWorkflowTests::unchangedInputSurvivesRevisionDrift() {
    QFETCH(QString, stage);
    const auto snapshot = captureTask(stage, *piece);
    QVERIFY(runtime().project().renameTrack(commandContext(), trackId,
                                            QStringLiteral("Renamed while inference runs")));
    QVERIFY(runtime().documentVersion().revision > snapshot.documentVersion.revision);
    QCOMPARE(runtime().documentVersion().documentId, snapshot.documentVersion.documentId);

    // Re-segmenting unchanged notes advances the clip revision while preserving this piece.
    clip->reSegment(context->m_appModel->timeline());
    QCOMPARE(clip->findPieceById(snapshot.pieceId), piece);
    QVERIFY(clip->inferenceRevision() > snapshot.clipRevision);
    QCOMPARE(InferControllerHelper::buildSemanticSignature(stage, *piece, snapshot.singer),
             snapshot.inputSignature);
    InferenceTaskResolution resolution;
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution), Decision::Apply);
    QCOMPARE(resolution.clip, clip);
    QCOMPARE(resolution.piece, piece);
    QCOMPARE(resolution.notes, QList<Note *>({note}));
    QVERIFY(resolution.dropReason.isEmpty());
}

void ApplicationWorkflowTests::editSessionControlsResultDeferral_data() {
    using Domain = AppStatus::EditObjectType;
    QTest::addColumn<QString>("stage");
    QTest::addColumn<int>("domain");
    QTest::addColumn<QString>("scope");
    QTest::addColumn<bool>("deferred");
    QTest::newRow("same-note") << QStringLiteral("acoustic") << int(Domain::Note)
                               << QStringLiteral("note") << true;
    QTest::newRow("other-clip") << QStringLiteral("acoustic") << int(Domain::Note)
                                << QStringLiteral("other-clip") << false;
    QTest::newRow("piece-phonemes")
        << QStringLiteral("duration") << int(Domain::Phoneme) << QStringLiteral("piece") << true;
    QTest::newRow("whole-clip") << QStringLiteral("acoustic") << int(Domain::Clip)
                                << QStringLiteral("clip") << true;
    QTest::newRow("pitch-affects-acoustic")
        << QStringLiteral("acoustic") << int(Domain::Param) << QStringLiteral("pitch") << true;
    QTest::newRow("pitch-does-not-affect-duration")
        << QStringLiteral("duration") << int(Domain::Param) << QStringLiteral("pitch") << false;
}

void ApplicationWorkflowTests::editSessionControlsResultDeferral() {
    QFETCH(QString, stage);
    QFETCH(int, domain);
    QFETCH(QString, scope);
    QFETCH(bool, deferred);
    const auto snapshot = captureTask(stage, *piece);
    EditSession session;
    session.domain = static_cast<AppStatus::EditObjectType>(domain);
    session.clipId = scope == QStringLiteral("other-clip") ? otherClip->id() : clip->id();
    if (scope == QStringLiteral("note"))
        session.noteIds = {note->id()};
    else if (scope == QStringLiteral("other-clip"))
        session.noteIds = {(*otherClip->notes().begin())->id()};
    else if (scope == QStringLiteral("piece"))
        session.pieceIds = {piece->id()};
    else if (scope == QStringLiteral("pitch"))
        session.params = {ParamInfo::Pitch};
    const auto sessionId = editSessionManager->beginTransaction(session);
    QVERIFY(sessionId != 0);

    InferenceApplyGate::Options options;
    options.checkEditSession = true;
    options.expectedNoteCount = snapshot.noteIds.size();
    InferenceTaskResolution resolution;
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution, options),
             deferred ? Decision::Defer : Decision::Apply);
    QCOMPARE(resolution.clip, clip);
    QCOMPARE(resolution.piece, piece);
    QCOMPARE(resolution.notes, QList<Note *>({note}));
    QCOMPARE(resolution.dropReason, deferred ? QStringLiteral("edit-session-conflict") : QString());
    QCOMPARE(runtime().documentVersion(), snapshot.documentVersion);

    editSessionManager->endTransaction(sessionId, EditSessionEndReason::Discard);
    QVERIFY(!editSessionManager->hasActiveTransaction());
    QCOMPARE(InferenceApplyGate::resolve(snapshot, resolution, options), Decision::Apply);
    QVERIFY(resolution.dropReason.isEmpty());
}

void ApplicationWorkflowTests::
    publicParameterTransformsUseCapabilitiesAndPreserveOtherRanges_data() {
    QTest::addColumn<bool>("modulatePitch");
    QTest::newRow("scale-breathiness") << false;
    QTest::newRow("modulate-pitch") << true;
}

void ApplicationWorkflowTests::publicParameterTransformsUseCapabilitiesAndPreserveOtherRanges() {
    QFETCH(bool, modulatePitch);
    const auto parameterName =
        modulatePitch ? QStringLiteral("pitch") : QStringLiteral("breathiness");
    const auto parameterKind = modulatePitch ? ParamInfo::Pitch : ParamInfo::Breathiness;
    using namespace Automation;
    AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    AutomationFileGuard files;
    AdmissionController admission;
    PublicAutomationRegistry registry(runtime(), access, files, admission);
    const auto document = runtime().documentVersion().documentId;
    const auto clipId = ClipId(clip->id());
    const auto capabilities =
        registry.invoke(QStringLiteral("parameters.get_capabilities"),
                        {
                            {"document_id", document.toString()},
                            {"clip_id",     clipId.value()     }
    });
    QVERIFY2(capabilities, qPrintable(capabilities ? QString{} : capabilities.getError().message));
    QJsonObject available;
    for (const auto &value : capabilities.get()
                                 .value(QStringLiteral("capabilities"))
                                 .toObject()
                                 .value(QStringLiteral("parameters"))
                                 .toArray()) {
        const auto parameter = value.toObject();
        if (parameter.value(QStringLiteral("name")).toString() == parameterName)
            available = parameter;
    }
    QVERIFY(!available.isEmpty());
    QVERIFY(available.value(QStringLiteral("editable")).toBool());
    const auto range = available.value(QStringLiteral("range")).toObject();
    const auto minimum = range.value(QStringLiteral("minimum")).toInt();
    const auto maximum = range.value(QStringLiteral("maximum")).toInt();
    QVERIFY(maximum > minimum);
    const auto baseline = note->keyIndex() * 100;
    const auto initialValue = modulatePitch ? baseline + 300 : minimum + (maximum - minimum) / 2;
    CurveDraftDto curve;
    curve.values = QList<int>(385, initialValue);
    QJsonArray values;
    for (const auto value : curve.values)
        values.append(value);
    const auto beforeDraw = runtime().documentVersion();
    const auto contentBeforeDraw = TestSupport::projectSnapshot(*context->m_appModel);
    const auto drawn =
        registry.invoke(QStringLiteral("parameters.draw"),
                        {
                            {"document_id",       document.toString()                     },
                            {"expected_revision", static_cast<qint64>(beforeDraw.revision)},
                            {"clip_id",           clipId.value()                          },
                            {"name",              available.value(QStringLiteral("name")) },
                            {"local_start",       curve.localStart                        },
                            {"step",              curve.step                              },
                            {"values",            values                                  }
    });
    QVERIFY2(drawn, qPrintable(drawn ? QString{} : drawn.getError().message));
    QCOMPARE(runtime().documentVersion().revision, beforeDraw.revision + 1);
    const auto prepared =
        runtime().parameters().getParameter(document, clipId, parameterKind, Param::Edited);
    QVERIFY(prepared);
    QCOMPARE(prepared.get().curves.size(), 1);
    QCOMPARE(prepared.get().curves.first().localStart, curve.localStart);
    QCOMPARE(prepared.get().curves.first().step, curve.step);
    QCOMPARE(prepared.get().curves.first().values, curve.values);
    const auto contentAfterDraw = TestSupport::projectSnapshot(*context->m_appModel);
    QVERIFY(runtime().history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDraw);
    QVERIFY(runtime().history().redo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentAfterDraw);
    historyManager->reset();
    const auto before = runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    QJsonObject request{
        {"document_id",       document.toString()                 },
        {"expected_revision", static_cast<qint64>(before.revision)},
        {"clip_id",           clipId.value()                      },
        {"local_start",       modulatePitch ? 600 : 480           },
        {"local_end",         modulatePitch ? 840 : 960           },
        {"transition_start",  modulatePitch ? 540 : 240           },
        {"transition_end",    modulatePitch ? 900 : 1200          },
        {"factor",            0.0                                 },
    };
    if (!modulatePitch)
        request.insert(QStringLiteral("name"), parameterName);
    const auto transformed = registry.invoke(modulatePitch ? QStringLiteral("parameters.modulate")
                                                           : QStringLiteral("parameters.scale"),
                                             request);
    QVERIFY2(transformed, qPrintable(transformed ? QString{} : transformed.getError().message));
    const auto result =
        runtime().parameters().getParameter(document, clipId, parameterKind, Param::Edited);
    QVERIFY(result);
    const auto sampleAt = [&](int tick) -> std::optional<int> {
        for (const auto &segment : result.get().curves) {
            if (segment.type == CurveDraftDto::Type::Draw && segment.step > 0 &&
                tick >= segment.localStart &&
                tick < segment.localStart + segment.values.size() * segment.step)
                return segment.values.at((tick - segment.localStart) / segment.step);
        }
        return std::nullopt;
    };
    const auto target = modulatePitch ? baseline : minimum;
    QCOMPARE(sampleAt(720), std::optional<int>(target));
    QCOMPARE(sampleAt(120), std::optional<int>(initialValue));
    QCOMPARE(sampleAt(1440), std::optional<int>(initialValue));
    const auto transition = sampleAt(modulatePitch ? 570 : 360);
    QVERIFY(transition && *transition > target && *transition < initialValue);
    QCOMPARE(runtime().documentVersion().revision, before.revision + 1);
    QVERIFY(runtime().history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationWorkflowTests::restartInferenceReleasesReplacedTask_data() {
    QTest::addColumn<bool>("completionQueued");
    QTest::newRow("running-worker") << false;
    QTest::newRow("completion-queued") << true;
}

void ApplicationWorkflowTests::prepareInferenceTarget(
    AppStatus::ModuleStatus &previousPackageStatus) {
    const QPointer<SingingClip> targetClip(clip);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->languageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    QTRY_VERIFY_WITH_TIMEOUT(
        appStatus->packageModuleStatus.get() != AppStatus::ModuleStatus::Loading, 10000);
    previousPackageStatus = appStatus->packageModuleStatus.get();
    // Supply package availability without installing a singer or loading its models.
    appStatus->packageModuleStatus = AppStatus::ModuleStatus::Ready;
    // Finish startup retries while the document still has no selected singer.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QVERIFY(targetClip);
    {
        const QSignalBlocker blockVoiceNotification(targetClip);
        const SingerInfo singer(SingerIdentifier{QStringLiteral("missing-singer"),
                                                 QStringLiteral("workflow-test"),
                                                 QVersionNumber(1, 0, 0)});
        targetClip->setOwnSingerAndSpeaker(singer, {});
    }
    targetClip->removeAllPieces();
    targetClip->reSegment(context->m_appModel->timeline());
    QCOMPARE(targetClip->pieces().size(), 1);
    piece = targetClip->pieces().first();
}

void ApplicationWorkflowTests::restartInferenceReleasesReplacedTask() {
    QFETCH(bool, completionQueued);
    auto packageStatus = appStatus->packageModuleStatus.get();
    const auto restorePackageStatus =
        qScopeGuard([&packageStatus] { appStatus->packageModuleStatus = packageStatus; });
    prepareInferenceTarget(packageStatus);
    if (QTest::currentTestFailed())
        return;
    const QPointer<InferPiece> targetPiece(piece);
    const auto targetPieceId = targetPiece->id();

    QSemaphore workerEntered;
    QSemaphore releaseWorker;
    std::atomic_bool paused = false;
    std::atomic_bool replacementPaused = false;
    QObject observations;
    QPointer<InferDurationTask> firstTask;
    int firstTaskId = -1;
    int replacementTaskId = -1;
    bool replacementFinished = false;
    bool replacementRequested = false;
    bool staleError = false;
    connect(targetPiece, &InferPiece::stateChanged, &observations, [&](const QString &state) {
        if (replacementRequested && !replacementFinished &&
            state.endsWith(QStringLiteral(".Error")))
            staleError = true;
    });
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *duration = qobject_cast<InferDurationTask *>(task);
                if (change != TaskManager::Added || !duration ||
                    duration->pieceId() != targetPieceId)
                    return;
                if (firstTaskId < 0) {
                    firstTask = duration;
                    firstTaskId = duration->id();
                    // Pause the real worker before it requests the external singer session.
                    connect(
                        duration, &Task::statusUpdated, &observations,
                        [&](const TaskStatus &) {
                            if (!paused.exchange(true)) {
                                workerEntered.release();
                                releaseWorker.acquire();
                            }
                        },
                        Qt::DirectConnection);
                    if (completionQueued) {
                        // The state receiver queues its transition before this observer restarts
                        // it.
                        connect(
                            duration, &Task::finished, &observations,
                            [&] {
                                replacementRequested = true;
                                inferController->restartPieceInference(*targetPiece);
                            },
                            Qt::QueuedConnection);
                    }
                } else {
                    replacementTaskId = duration->id();
                    if (completionQueued) {
                        connect(
                            duration, &Task::statusUpdated, &observations,
                            [&](const TaskStatus &) {
                                if (!replacementPaused.exchange(true))
                                    releaseWorker.acquire();
                            },
                            Qt::DirectConnection);
                    }
                    connect(
                        duration, &Task::finished, &observations,
                        [&] { replacementFinished = true; }, Qt::QueuedConnection);
                }
            });
    const auto drainTasks = qScopeGuard([&] {
        releaseWorker.release();
        inferController->cancelPieceInference(targetPieceId);
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    });

    targetPiece->state = QStringLiteral("Ready");
    inferController->restartPieceInference(*targetPiece);
    QCOMPARE(targetPiece->state.get(), QStringLiteral("Duration.Pending"));
    QCOMPARE(targetPiece->acousticInferStatus.get(), Pending);
    QTRY_VERIFY_WITH_TIMEOUT(workerEntered.available() == 1, 5000);
    QVERIFY(firstTask);
    QVERIFY(firstTask->started());
    QVERIFY(!firstTask->stopped());
    QVERIFY(targetPiece);
    const QPointer<InferPipeline> firstPipeline =
        targetPiece->findChild<InferPipeline *>(Qt::FindDirectChildrenOnly);
    QVERIFY(firstPipeline);

    if (completionQueued) {
        releaseWorker.release();
    } else {
        replacementRequested = true;
        inferController->restartPieceInference(*targetPiece);
    }
    QTRY_VERIFY_WITH_TIMEOUT(firstPipeline.isNull() && replacementTaskId >= 0, 5000);
    QVERIFY2(!staleError, "A replaced pipeline must not publish its queued failure to the piece");
    QVERIFY(targetPiece);
    const QPointer<InferPipeline> replacementPipeline =
        targetPiece->findChild<InferPipeline *>(Qt::FindDirectChildrenOnly);
    QVERIFY(replacementPipeline);
    QPointer<InferPipeline> backgroundPipeline = new InferPipeline(*targetPiece);
    const auto removeBackgroundPipeline = qScopeGuard([&] { delete backgroundPipeline.data(); });
    enum class AcousticPermitPhase { Background, Requested, Completed };
    for (const auto phase : {AcousticPermitPhase::Background, AcousticPermitPhase::Requested,
                             AcousticPermitPhase::Completed}) {
        auto *subject = phase == AcousticPermitPhase::Background ? backgroundPipeline.data()
                                                                 : replacementPipeline.data();
        QVERIFY(targetPiece);
        QVERIFY(subject);
        verifyAcousticGate(*subject, phase == AcousticPermitPhase::Requested,
                           phase == AcousticPermitPhase::Completed);
        if (QTest::currentTestFailed())
            return;
    }
    releaseWorker.release();
    QTRY_VERIFY_WITH_TIMEOUT(replacementFinished, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!taskManager->findTaskById(firstTaskId) &&
                                 !taskManager->findTaskById(replacementTaskId),
                             5000);
    // An unavailable singer must fail the replacement normally instead of leaving it queued.
    QTRY_VERIFY_WITH_TIMEOUT(
        targetPiece && targetPiece->state.get() == QStringLiteral("Duration.Error"), 5000);
    QCOMPARE(targetPiece->acousticInferStatus.get(), Failed);
    QVERIFY2(!staleError, "Only the replacement task may publish its terminal state");
}

void ApplicationWorkflowTests::publicInferenceStartsBeforeQueuedDocumentChanges_data() {
    QTest::addColumn<bool>("removeTarget");
    QTest::addColumn<bool>("retryWithVoice");
    QTest::newRow("cancel-running") << false << false;
    QTest::newRow("remove-running-target") << true << false;
    QTest::newRow("cancel-running-then-retry") << false << true;
}

void ApplicationWorkflowTests::publicInferenceStartsBeforeQueuedDocumentChanges() {
    QFETCH(bool, removeTarget);
    QFETCH(bool, retryWithVoice);
    auto packageStatus = appStatus->packageModuleStatus.get();
    const auto restorePackageStatus =
        qScopeGuard([&packageStatus] { appStatus->packageModuleStatus = packageStatus; });
    if (retryWithVoice)
        prepareVoicebankTarget();
    else
        prepareInferenceTarget(packageStatus);
    if (QTest::currentTestFailed())
        return;
    const auto targetPieceId = piece->id();
    const auto services = Automation::createPublicAutomationHostServices(
        runtime(), context->m_appModel, &SynthrtEngine::instance());
    Automation::PublicInferenceStartRequest request;
    request.command = commandContext();
    request.command.source = Automation::InvocationSource::PublicJsonRpc;
    request.scope = {
        {QStringLiteral("kind"),     QStringLiteral("clip")},
        {QStringLiteral("clip_ids"), QJsonArray{clip->id()}}
    };

    QVERIFY(runtime().project().renameTrack(commandContext(), trackId,
                                            QStringLiteral("Edited before admission")));
    const auto rejected = services.startInference(request);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::RevisionConflict);

    QObject observations;
    QSemaphore workerEntered;
    QSemaphore releaseWorker;
    std::atomic_bool paused = false;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *duration = qobject_cast<InferDurationTask *>(task);
                if (change != TaskManager::Added || !duration ||
                    duration->pieceId() != targetPieceId)
                    return;
                connect(
                    duration, &Task::statusUpdated, &observations,
                    [&](const TaskStatus &) {
                        if (!paused.exchange(true)) {
                            workerEntered.release();
                            releaseWorker.acquire();
                        }
                    },
                    Qt::DirectConnection);
            });
    const auto drainTasks = qScopeGuard([&] {
        releaseWorker.release();
        inferController->cancelPieceInference(targetPieceId);
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    });

    bool queuedEditApplied = false;
    QTimer::singleShot(0, &observations, [&] {
        queuedEditApplied = bool(runtime().project().renameTrack(
            commandContext(), trackId, QStringLiteral("Edited while inference starts")));
    });
    request.command.expected = runtime().documentVersion();
    const auto accepted = services.startInference(request);
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    const auto snapshot = [&] {
        return runtime().tasks().getTask(accepted.get().document.documentId, accepted.get().taskId);
    };
    const auto taskFailed = [&] {
        const auto task = snapshot();
        return !task || task.get().state == Automation::AutomationTaskState::Failed;
    };
    QTRY_VERIFY_WITH_TIMEOUT(queuedEditApplied && (workerEntered.available() == 1 || taskFailed()),
                             5000);
    const auto running = snapshot();
    QVERIFY(running);
    QCOMPARE(running.get().state, Automation::AutomationTaskState::Running);
    QCOMPARE(workerEntered.available(), 1);
    QVERIFY(runtime().documentVersion().revision > accepted.get().document.revision);

    if (removeTarget) {
        const auto targetClipId = Automation::ClipId(clip->id());
        QVERIFY(runtime().project().removeClips(commandContext(), {targetClipId}));
        QVERIFY(!context->m_appModel->findClipById(targetClipId.value()));
    } else {
        const auto targetTrack = Automation::TrackId(context->m_appModel->tracks().last()->id());
        QVERIFY(targetTrack != trackId);
        QVERIFY(runtime().project().moveClips(commandContext(),
                                              {
                                                  {.id = Automation::ClipId(clip->id()),
                                                   .targetTrackId = targetTrack,
                                                   .start = clip->start()}
        }));
        QCOMPARE(snapshot().get().state, Automation::AutomationTaskState::Running);
        QVERIFY(runtime().history().undo(commandContext()));
        QCOMPARE(snapshot().get().state, Automation::AutomationTaskState::Running);
        QVERIFY(runtime().history().redo(commandContext()));
        QCOMPARE(snapshot().get().state, Automation::AutomationTaskState::Running);
        auto cancelContext = commandContext();
        cancelContext.source = Automation::InvocationSource::PublicJsonRpc;
        const auto canceled = runtime().tasks().cancelTask(cancelContext, accepted.get().taskId);
        QVERIFY(canceled);
    }
    const auto afterChange = runtime().documentVersion();
    const auto afterContent = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *afterUndo = HistoryManager::instance()->nextUndoEntry();
    releaseWorker.release();
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto terminal = snapshot();
    QVERIFY(terminal);
    QCOMPARE(terminal.get().state, removeTarget ? Automation::AutomationTaskState::Failed
                                                : Automation::AutomationTaskState::Canceled);
    QVERIFY(!terminal.get().mutation);
    if (removeTarget) {
        QVERIFY(terminal.get().error);
        QCOMPARE(terminal.get().error->fieldPath, QStringLiteral("scope"));
    }
    QCOMPARE(runtime().documentVersion(), afterChange);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), afterContent);
    QCOMPARE(HistoryManager::instance()->nextUndoEntry(), afterUndo);
    if (retryWithVoice) {
        request.command = commandContext();
        request.command.source = Automation::InvocationSource::PublicJsonRpc;
        const auto retry = services.startInference(request);
        QVERIFY2(retry, qPrintable(retry ? QString{} : retry.getError().message));
        QVERIFY(retry.get().taskId != accepted.get().taskId);
        const auto retryState = [&] {
            const auto task =
                runtime().tasks().getTask(retry.get().document.documentId, retry.get().taskId);
            return task ? task.get().state : Automation::AutomationTaskState::Failed;
        };
        QTRY_COMPARE_WITH_TIMEOUT(retryState(), Automation::AutomationTaskState::Succeeded, 15000);
        QVERIFY(inferenceSettled(clip));
        QCOMPARE(clip->pieces().first()->state.get(), QStringLiteral("Ready"));
        QCOMPARE(snapshot().get().state, Automation::AutomationTaskState::Canceled);
        QCOMPARE(HistoryManager::instance()->nextUndoEntry(), afterUndo);
    }
}

void ApplicationWorkflowTests::cleanup() {
    if (context)
        editSessionManager->clear();
    clip = nullptr;
    otherClip = nullptr;
    piece = nullptr;
    note = nullptr;
}

void ApplicationWorkflowTests::cleanupTestCase() {
    context.reset();
    if (dataRootInstalled) {
        if (previousDataRoot.isNull())
            qunsetenv("DSEL_TEST_DATA_ROOT");
        else
            qputenv("DSEL_TEST_DATA_ROOT", previousDataRoot);
    }
}

void ApplicationWorkflowTests::verifyAcousticGate(InferPipeline &pipeline, bool immediateExpected,
                                                  bool completeFirst) {
    const QPointer<InferPiece> targetPiece(&pipeline.piece());
    const QPointer<InferPipeline> targetPipeline(&pipeline);
    if (completeFirst) {
        QStateMachine readyMachine;
        auto *ready = new PlaybackReadyState(pipeline);
        readyMachine.addState(ready);
        readyMachine.setInitialState(ready);
        readyMachine.start();
        QTRY_VERIFY(targetPiece && targetPiece->state.get() == QStringLiteral("Ready"));
    }
    QVERIFY(targetPiece);
    QVERIFY(targetPipeline);
    // Exercise the production acoustic gate with a completed variance snapshot.
    pipeline.setApplyContext(captureTask(QStringLiteral("variance"), *targetPiece));
    QStateMachine gateMachine;
    auto *variance = new UpdateVarianceState(pipeline);
    gateMachine.addState(variance);
    gateMachine.setInitialState(variance);
    QSignalSpy immediate(variance, &UpdateVarianceState::updateSuccessWithImmediateInference);
    QSignalSpy lazy(variance, &UpdateVarianceState::updateSuccessWithLazyInference);
    gateMachine.start();
    QTRY_VERIFY(immediate.count() + lazy.count() == 1);
    QCOMPARE(immediate.count(), immediateExpected ? 1 : 0);
    QCOMPARE(lazy.count(), immediateExpected ? 0 : 1);
    QVERIFY(!context->m_appOptions->inference()->autoStartInfer);
}

Automation::CoreRuntime &ApplicationWorkflowTests::runtime() {
    return *context->m_coreRuntime;
}

Automation::CommandContext ApplicationWorkflowTests::commandContext() {
    return {.expected = runtime().documentVersion(),
            .source = Automation::InvocationSource::InternalAutomation};
}
