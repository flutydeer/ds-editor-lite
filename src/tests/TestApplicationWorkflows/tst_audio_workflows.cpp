#include "tst_application_workflows.h"

#include "Model/ClipboardDataModel/ClipsInfo.h"

#include "Automation/ProjectAutomationDtos.h"

#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include "Modules/Audio/AudioContext.h"
#include "Modules/Audio/AudioExporter.h"
#include "Modules/Audio/AudioSettings.h"
#include "Controller/AudioDecodingController.h"
#include "Controller/PlaybackController.h"
#include "Controller/Tasks/DecodeAudioTask.h"
#include "Modules/Import/AudioFilePreparer.h"
#include "Modules/Inference/InferController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "../TestSupport/ProcessFixture.h"
#include "../TestSupport/ThreadPoolBarrier.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/History/HistoryManager.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>

#include <TalcsCore/AudioBuffer.h>
#include <TalcsCore/AudioSourceClipSeries.h>
#include <TalcsCore/FutureAudioSource.h>
#include <TalcsCore/FutureAudioSourceClipSeries.h>
#include <TalcsCore/MixerAudioSource.h>
#include <TalcsCore/TransportAudioSource.h>
#include <TalcsFormat/AudioFormatIO.h>

#include <QFile>
#include <QDir>
#include <QPromise>
#include <QScopeGuard>
#include <QSemaphore>
#include <QCryptographicHash>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <numbers>
#include <thread>

namespace {
    bool exportFinished(Automation::CoreRuntime &runtime, const Automation::DocumentId &document,
                        const Automation::TaskId &taskId) {
        const auto task = runtime.tasks().getTask(document, taskId);
        return task && (task.get().state == Automation::AutomationTaskState::Succeeded ||
                        task.get().state == Automation::AutomationTaskState::Failed ||
                        task.get().state == Automation::AutomationTaskState::Canceled);
    }

    class ControlledAudioRead final : public talcs::PositionableAudioSource {
    public:
        explicit ControlledAudioRead(float value, QSemaphore *entered = nullptr,
                                     QSemaphore *resume = nullptr)
            : m_value(value), m_entered(entered), m_resume(resume) {
        }

        qint64 length() const override {
            return 64;
        }

    protected:
        qint64 processReading(const talcs::AudioSourceReadData &data) override {
            if (m_entered) {
                m_entered->release();
                m_resume->acquire();
                m_entered = nullptr;
            }
            for (int channel = 0; channel < data.buffer->channelCount(); ++channel)
                std::fill_n(data.buffer->writePointerTo(channel, data.startPos), data.length,
                            m_value);
            return data.length;
        }

    private:
        float m_value;
        QSemaphore *m_entered;
        QSemaphore *m_resume;
    };

    bool writeAudio(const QString &path, const QVector<float> &samples) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        talcs::AudioFormatIO writer(&file);
        writer.setSampleRate(48000);
        writer.setChannelCount(1);
        writer.setFormat(talcs::AudioFormatIO::WAV | talcs::AudioFormatIO::FLOAT);
        return writer.open(talcs::AbstractAudioFormatIO::Write) &&
               writer.write(samples.constData(), samples.size()) == samples.size();
    }

    QVector<float> readMonoWave(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        talcs::AudioFormatIO decoder(&file);
        if (!decoder.open(talcs::AbstractAudioFormatIO::Read) || decoder.channelCount() != 1)
            return {};
        QVector<float> samples(decoder.length());
        if (decoder.read(samples.data(), samples.size()) != samples.size())
            return {};
        return samples;
    }

    qint64 readPlaybackBlock(AudioContext *audio, talcs::AudioBuffer &buffer, qint64 length) {
        qint64 frames = 0;
        std::thread callback([&] { frames = audio->preMixer()->read({&buffer, 0, length}); });
        callback.join();
        QCoreApplication::sendPostedEvents(audio, QEvent::MetaCall);
        return frames;
    }

    Automation::TrackDraftDto audioTrack(const QString &name, const QString &path) {
        Automation::ClipDraftDto clip;
        clip.type = Automation::ClipDraftDto::Type::Audio;
        clip.properties.name = name;
        clip.properties.length = 960;
        clip.properties.clipLen = 960;
        clip.audioPath = path;
        clip.audioInfo.sampleRate = 48000;
        clip.audioInfo.channels = 1;
        clip.audioInfo.frames = 48000;
        Automation::TrackDraftDto track;
        track.name = name;
        track.clips = {clip};
        return track;
    }
}

void ApplicationWorkflowTests::audioClipRangeChangesWaitForActiveReads_data() {
    QTest::addColumn<bool>("futureSources");
    QTest::newRow("audio-file-series") << false;
    QTest::newRow("inference-result-series") << true;
}

void ApplicationWorkflowTests::audioClipRangeChangesWaitForActiveReads() {
    QFETCH(bool, futureSources);
    QSemaphore readEntered;
    QSemaphore resumeRead;
    QSemaphore changeStarted;
    QSemaphore changeFinished;
    ControlledAudioRead playing(0.25f, &readEntered, &resumeRead);
    ControlledAudioRead moved(0.5f);
    const auto verifyRangeChange = [&](auto &series, auto *firstSource, auto *secondSource,
                                       auto finishPreparation) {
        series.insertClip(firstSource, 0, 0, 8);
        const auto changingClip = series.insertClip(secondSource, 64, 0, 8);
        QVERIFY(series.open(8, 48000));
        finishPreparation();
        talcs::AudioBuffer buffer(1, 8);
        qint64 frames = 0;
        bool changed = false;
        std::thread changer;
        std::thread reader([&] { frames = series.read({&buffer, 0, 8}); });
        const auto finishThreads = qScopeGuard([&] {
            resumeRead.release();
            if (reader.joinable())
                reader.join();
            if (changer.joinable())
                changer.join();
        });
        QVERIFY(readEntered.tryAcquire(1, 3000));
        changer = std::thread([&] {
            changeStarted.release();
            changed = series.setClipRange(changingClip, 128, 8);
            changeFinished.release();
        });
        QVERIFY(changeStarted.tryAcquire(1, 3000));
        const bool changedDuringRead = changeFinished.tryAcquire(1, 100);
        resumeRead.release();
        reader.join();
        changer.join();
        QVERIFY2(!changedDuringRead,
                 "The clip index changed while an audio read was traversing it");
        QVERIFY(changed);
        QCOMPARE(frames, qint64{8});
        for (int sample = 0; sample < 8; ++sample)
            QCOMPARE(buffer.sample(0, sample), 0.25f);
        series.setNextReadPosition(128);
        QCOMPARE(series.read({&buffer, 0, 8}), qint64{8});
        for (int sample = 0; sample < 8; ++sample)
            QCOMPARE(buffer.sample(0, sample), 0.5f);
    };
    if (futureSources) {
        talcs::FutureAudioSource first(QtFuture::makeReadyValueFuture(
            static_cast<talcs::PositionableAudioSource *>(&playing)));
        QPromise<talcs::PositionableAudioSource *> pending;
        pending.setProgressRange(0, 8);
        pending.start();
        talcs::FutureAudioSource second(pending.future());
        // Both opening the graph and reading it can precede the watcher notifications.
        talcs::FutureAudioSourceClipSeries series;
        series.setReadMode(talcs::FutureAudioSourceClipSeries::Block);
        verifyRangeChange(series, &first, &second, [&] {
            pending.addResult(static_cast<talcs::PositionableAudioSource *>(&moved));
            pending.finish();
        });
    } else {
        talcs::AudioSourceClipSeries series;
        verifyRangeChange(series, &playing, &moved, [] {});
    }
}

void ApplicationWorkflowTests::clipboardPayloadWithoutSourceRouteKeepsTheCascadeOff() {
    // A payload written before the source route was recorded must not look like
    // a clip copied from a singer without any conversion route.
    // A clip whose route is unresolved must not claim a recorded source fallback.
    SingingClip detached;
    QVERIFY(!Automation::clipDraftDto(detached).hasSourceFallbackLanguage);

    auto *clip = new SingingClip;
    clip->setName(QStringLiteral("Copied"));
    clip->setStart(0);
    clip->setLength(1920);
    clip->setClipLen(1920);
    auto *note = new Note;
    note->setLocalStart(0);
    note->setLength(480);
    note->setLyric(QStringLiteral("la"));
    note->setPronunciation(Pronunciation(QStringLiteral("la"), QStringLiteral("manual")));
    clip->insertNote(note);
    ClipsInfo info;
    info.clips.append(clip);
    auto payload = ClipsInfo::serializeToJson(info);
    const auto clips = payload.value(QStringLiteral("clips")).toArray();
    QVERIFY(!clips.isEmpty());
    auto clipObject = clips.first().toObject();
    QVERIFY(clipObject.contains(QStringLiteral("sourceFallbackRecorded")));
    QVERIFY2(!clipObject.value(QStringLiteral("sourceFallbackRecorded")).toBool(),
             "an unresolved source route must not be recorded as a known fallback");
    clipObject.remove(QStringLiteral("sourceFallbackRecorded"));
    clipObject.remove(QStringLiteral("sourceFallbackLanguage"));
    payload[QStringLiteral("clips")] = QJsonArray{clipObject};

    const auto previous = ClipsInfo::deserializeFromJson(payload);
    QCOMPARE(previous.clips.size(), 1);
    Track track;
    const auto inserts = previous.preparePaste({&track}, 0, 0);
    QCOMPARE(inserts.size(), 1);
    QVERIFY2(!inserts.first().clip.hasSourceFallbackLanguage,
             "an older payload must not claim a recorded source route");
    delete clip;
}
void ApplicationWorkflowTests::audioClipTrimmingAndMovingPreserveRealtimeDurations() {
    auto &core = runtime();
    QVERIFY(core.timeline().setTempo(commandContext(), 0, 120));
    QVERIFY(core.timeline().setTempo(commandContext(), 1920, 60));
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Backing");
    const auto insertedTrack = core.project().insertTrack(commandContext(), 0, track);
    QVERIFY(insertedTrack);
    const Automation::TrackId first(insertedTrack.get().affectedObjects.first().value);
    track.name = QStringLiteral("Alternate");
    const auto alternate = core.project().insertTrack(commandContext(), 1, track);
    QVERIFY(alternate);
    const Automation::TrackId second(alternate.get().affectedObjects.first().value);
    Automation::ClipDraftDto draft;
    draft.type = Automation::ClipDraftDto::Type::Audio;
    draft.properties.name = QStringLiteral("Timed audio");
    draft.properties.start = 960;
    draft.properties.length = 1440;
    draft.properties.clipLen = 1440;
    draft.properties.trimStartMs = 500;
    draft.properties.playLengthMs = 2000;
    draft.properties.materialLengthMs = 4000;
    draft.hasRealTimeAnchor = true;
    draft.audioPath = QStringLiteral("fixture-audio.wav");
    const auto inserted = core.project().insertClips(commandContext(), {
                                                                           {first, draft}
    });
    QVERIFY(inserted);
    const Automation::ClipId id(inserted.get().affectedObjects.first().value);
    auto *audio = qobject_cast<AudioClip *>(context->m_appModel->findClipById(id.value()));
    QVERIFY(audio);
    const auto properties = [&] { return Automation::clipDraftDto(*audio).properties; };
    QCOMPARE(properties().start + properties().clipStart, 960);
    QCOMPARE(properties().clipLen, 1440);
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    historyManager->reset();
    const auto before = core.documentVersion();

    QVERIFY(core.project().resizeClipLeft(commandContext(), id, 1440));
    QCOMPARE(properties().start + properties().clipStart, 1440);
    QCOMPARE(properties().start + properties().clipStart + properties().clipLen, 2400);
    QCOMPARE(properties().trimStartMs, 1000.0);
    QCOMPARE(properties().playLengthMs, 1500.0);
    QVERIFY(core.project().resizeClipRight(commandContext(), id, 2160));
    QCOMPARE(properties().start + properties().clipStart + properties().clipLen, 2160);
    QCOMPARE(properties().trimStartMs, 1000.0);
    QCOMPARE(properties().playLengthMs, 1000.0);

    const auto beforeMove = core.documentVersion();
    const QList<Automation::ClipMoveDto> move{
        {.id = id, .targetTrackId = first, .start = 2880}
    };
    auto previewContext = commandContext();
    previewContext.validateOnly = true;
    const auto preview = core.project().moveClips(previewContext, move);
    QVERIFY(preview && preview.get().changed);
    QCOMPARE(core.documentVersion(), beforeMove);
    QCOMPARE(properties().start + properties().clipStart, 1440);
    QVERIFY(core.project().moveClips(commandContext(), move));
    QCOMPARE(properties().start + properties().clipStart, 2880);
    QCOMPARE(properties().clipLen, 480);
    QCOMPARE(properties().trimStartMs, 1000.0);
    QCOMPARE(properties().playLengthMs, 1000.0);
    QVERIFY(core.project().moveClips(commandContext(),
                                     {
                                         {.id = id, .targetTrackId = second, .start = 3360}
    }));
    Track *owner = nullptr;
    QCOMPARE(context->m_appModel->findClipById(id.value(), owner), audio);
    QVERIFY(owner);
    QCOMPARE(owner->id(), second.value());
    QCOMPARE(properties().start + properties().clipStart, 3360);
    QCOMPARE(properties().clipLen, 480);
    QCOMPARE(properties().materialLengthMs, 4000.0);
    QCOMPARE(core.documentVersion().revision, before.revision + 4);
    for (int i = 0; i < 4; ++i)
        QVERIFY(core.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationWorkflowTests::audioExportRespectsRangeMixAndMute() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QVector<float> changingSignal(48000, 0.125f);
    std::fill(changingSignal.begin() + 24000, changingSignal.end(), 0.25f);
    const auto firstPath = files.filePath(QStringLiteral("changing.wav"));
    const auto secondPath = files.filePath(QStringLiteral("constant.wav"));
    QVERIFY(writeAudio(firstPath, changingSignal));
    QVERIFY(writeAudio(secondPath, QVector<float>(48000, 0.0625f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Changing"), firstPath),
                       audioTrack(QStringLiteral("Constant"), secondPath)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    const auto releaseAudio = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    QVERIFY(runtime().timeline().setTempo(commandContext(), 0, 120));

    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    QVERIFY(fileGuard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, fileGuard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    const auto editMix = [&](const QString &operation, QJsonObject arguments) {
        const auto version = runtime().documentVersion();
        arguments.insert(QStringLiteral("document_id"), version.documentId.toString());
        arguments.insert(QStringLiteral("base_revision"), qint64(version.revision));
        return registry.invoke(operation, arguments);
    };
    const auto capabilities = registry.invoke(
        QStringLiteral("exports.audio.get_capabilities"),
        {
            {QStringLiteral("document_id"), runtime().documentVersion().documentId.toString()}
    });
    QVERIFY2(capabilities, qPrintable(capabilities ? QString{} : capabilities.getError().message));
    int selectedSource = -1;
    for (const auto &value : capabilities.get()
                                 .value(QStringLiteral("capabilities"))
                                 .toObject()
                                 .value(QStringLiteral("sources"))
                                 .toArray()) {
        const auto source = value.toObject();
        if (source.value(QStringLiteral("name")).toString() == QStringLiteral("Changing"))
            selectedSource = source.value(QStringLiteral("id")).toInt(-1);
    }
    QVERIFY(selectedSource >= 0);
    QJsonObject options{
        {"format",       "wav"                     },
        {"sample_rate",  48000                     },
        {"channel_mode", "mono"                    },
        {"mixing_mode",  "mixed"                   },
        {"source",       "custom"                  },
        {"source_ids",   QJsonArray{selectedSource}}
    };

    const auto exportSamples = [&](const QString &name, QVector<float> &samples,
                                   talcs::AudioFormatIO::MajorFormat expectedFormat,
                                   QStringList *warnings = nullptr) {
        const auto before = runtime().documentVersion();
        QJsonObject arguments{
            {"document_id", before.documentId.toString()},
            {"path",        files.filePath(name)        },
            {"options",     options                     }
        };
        const auto preview = registry.invoke(QStringLiteral("exports.audio.preview"), arguments);
        QVERIFY2(preview, qPrintable(preview ? QString{} : preview.getError().message));
        const auto targets = preview.get()
                                 .value(QStringLiteral("plan"))
                                 .toObject()
                                 .value(QStringLiteral("targets"))
                                 .toArray();
        QCOMPARE(targets.size(), 1);
        const QFileInfo target(targets.first().toString());
        QCOMPARE(target.fileName(), name);
        QCOMPARE(QDir(target.absolutePath()).canonicalPath(), QDir(files.path()).canonicalPath());
        QVERIFY(!target.exists());
        arguments.insert(QStringLiteral("overwrite_policy"), QStringLiteral("reject"));
        const auto accepted = registry.invoke(QStringLiteral("exports.audio.start"), arguments);
        QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
        const auto taskId = Automation::TaskId::fromString(
            accepted.get().value(QStringLiteral("task_id")).toString());
        QVERIFY(!taskId.isNull());
        QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), before.documentId, taskId), 10000);
        const auto task = runtime().tasks().getTask(before.documentId, taskId);
        QVERIFY(task);
        QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
                 qPrintable(task.get().error ? task.get().error->message : QString{}));
        if (warnings) {
            QVERIFY(task.get().mutation);
            *warnings = task.get().mutation->warnings;
        }
        QFile file(files.filePath(name));
        QVERIFY(file.open(QIODevice::ReadOnly));
        talcs::AudioFormatIO decoder(&file);
        QVERIFY2(decoder.open(talcs::AbstractAudioFormatIO::Read),
                 qPrintable(decoder.errorString()));
        QCOMPARE(decoder.majorFormat(), expectedFormat);
        QCOMPARE(decoder.sampleRate(), 48000.0);
        const int channels =
            options.value(QStringLiteral("channel_mode")) == QStringLiteral("mono") ? 1 : 2;
        QCOMPARE(decoder.channelCount(), channels);
        QCOMPARE(decoder.length(), qint64{48000});
        samples.resize(decoder.length() * channels);
        QCOMPARE(decoder.read(samples.data(), decoder.length()), decoder.length());
        QVERIFY(std::all_of(samples.cbegin(), samples.cend(),
                            [](float sample) { return std::isfinite(sample); }));
    };

    QVector<float> selected;
    exportSamples(QStringLiteral("selected.wav"), selected, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    const auto middle = selected.size() * 3 / 4;
    QVERIFY(selected.at(middle) > 0.1f);
    QVERIFY(std::abs(selected.at(middle) - selected.at(middle + 1000)) < 1e-6f);
    QVERIFY(std::abs(selected.at(middle) / selected.at(selected.size() / 4) - 2.0f) < 1e-5f);

    options.insert(QStringLiteral("source"), QStringLiteral("all"));
    options.remove(QStringLiteral("source_ids"));
    QVector<float> mixed;
    exportSamples(QStringLiteral("mixed.wav"), mixed, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(std::abs(mixed.at(middle) / selected.at(middle) - 1.25f) < 1e-5f);

    const auto masterSnapshot = [&] {
        return registry.invoke(QStringLiteral("master.get"),
                               {
                                   {QStringLiteral("document_id"),
                                    runtime().documentVersion().documentId.toString()}
        });
    };
    const auto initialMaster = masterSnapshot();
    QVERIFY2(initialMaster,
             qPrintable(initialMaster ? QString{} : initialMaster.getError().message));
    const auto initialMasterState =
        initialMaster.get().value(QStringLiteral("snapshot")).toObject();
    QCOMPARE(initialMasterState.value(QStringLiteral("pan")).toDouble(), 0.0);
    const auto beforeMasterPan = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoBeforeMasterPan = historyManager->nextUndoEntry();
    options.insert(QStringLiteral("channel_mode"), QStringLiteral("stereo"));
    QVector<float> centeredMaster;
    exportSamples(QStringLiteral("master-centered.wav"), centeredMaster, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(centeredMaster.at(middle * 2) > 0.1f);
    QCOMPARE(centeredMaster.at(middle * 2), centeredMaster.at(middle * 2 + 1));
    QVERIFY(editMix(QStringLiteral("master.set_mute"), {
                                                           {QStringLiteral("mute"), true}
    }));
    QVector<float> mutedMaster;
    exportSamples(QStringLiteral("master-muted.wav"), mutedMaster, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(std::all_of(mutedMaster.cbegin(), mutedMaster.cend(),
                        [](float sample) { return std::abs(sample) < 1e-6f; }));
    options.insert(QStringLiteral("mute_solo_enabled"), false);
    QVector<float> bypassedMasterMute;
    exportSamples(QStringLiteral("master-mute-bypassed.wav"), bypassedMasterMute,
                  talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(bypassedMasterMute, centeredMaster);
    options.remove(QStringLiteral("mute_solo_enabled"));
    QVector<float> muteRestoredAfterExport;
    exportSamples(QStringLiteral("master-mute-restored.wav"), muteRestoredAfterExport,
                  talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(muteRestoredAfterExport, mutedMaster);
    QVERIFY(editMix(QStringLiteral("history.undo"), {}));
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeMasterPan);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeMasterPan);
    QVERIFY(editMix(QStringLiteral("master.set_pan"), {
                                                          {QStringLiteral("pan"), 1.0}
    }));
    const auto pannedMaster = masterSnapshot();
    QVERIFY(pannedMaster);
    QCOMPARE(pannedMaster.get()
                 .value(QStringLiteral("snapshot"))
                 .toObject()
                 .value(QStringLiteral("pan"))
                 .toDouble(),
             1.0);
    QVector<float> rightMaster;
    exportSamples(QStringLiteral("master-right.wav"), rightMaster, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(rightMaster.at(middle * 2 + 1) > 0.1f);
    for (qsizetype index = 0; index < rightMaster.size(); index += 2)
        QVERIFY(std::abs(rightMaster.at(index)) < 1e-6f);
    QVERIFY(editMix(QStringLiteral("history.undo"), {}));
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeMasterPan);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeMasterPan);
    const auto restoredMaster = masterSnapshot();
    QVERIFY(restoredMaster);
    QCOMPARE(restoredMaster.get().value(QStringLiteral("snapshot")).toObject(), initialMasterState);
    QVector<float> restoredMasterSamples;
    exportSamples(QStringLiteral("master-restored.wav"), restoredMasterSamples,
                  talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(restoredMasterSamples, centeredMaster);
    options.insert(QStringLiteral("channel_mode"), QStringLiteral("mono"));

    historyManager->reset();
    const auto beforeMixChanges = TestSupport::projectSnapshot(*context->m_appModel);
    const auto firstTrack = context->m_appModel->tracks().first()->id();
    const auto secondTrack = context->m_appModel->tracks().at(1)->id();
    QVERIFY(
        editMix(QStringLiteral("tracks.set_solo"), {
                                                       {"track_id", firstTrack},
                                                       {"solo",     true      }
    }));
    QVector<float> solo;
    exportSamples(QStringLiteral("solo.wav"), solo, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(solo, selected);
    QVERIFY(
        editMix(QStringLiteral("tracks.set_solo"), {
                                                       {"track_id", firstTrack},
                                                       {"solo",     false     }
    }));
    QVERIFY(
        editMix(QStringLiteral("tracks.set_mute"), {
                                                       {"track_id", secondTrack},
                                                       {"mute",     true       }
    }));
    QVector<float> muted;
    exportSamples(QStringLiteral("muted.wav"), muted, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(muted, selected);

    const auto firstClip = (*context->m_appModel->tracks().first()->clips().begin())->id();
    QVERIFY(
        editMix(QStringLiteral("tracks.set_pan"), {
                                                      {"track_id", firstTrack},
                                                      {"pan",      -1.0      }
    }));
    options.insert(QStringLiteral("channel_mode"), QStringLiteral("stereo"));
    QVector<float> panned;
    exportSamples(QStringLiteral("left.wav"), panned, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(panned.at(middle * 2) > 0.1f);
    for (qsizetype i = 1; i < panned.size(); i += 2)
        QVERIFY(std::abs(panned.at(i)) < 1e-6f);

    QVERIFY(editMix(QStringLiteral("clips.set_gain"), {
                                                          {"clip_id", firstClip},
                                                          {"gain",    -6.0     }
    }));
    QVector<float> attenuated;
    exportSamples(QStringLiteral("attenuated.wav"), attenuated, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(std::abs(attenuated.at(middle * 2) / panned.at(middle * 2) -
                     std::pow(10.0, -6.0 / 20.0)) < 1e-5);

    QVERIFY(editMix(QStringLiteral("clips.set_mute"), {
                                                          {"clip_id", firstClip},
                                                          {"mute",    true     }
    }));
    QVector<float> silent;
    exportSamples(QStringLiteral("silent.wav"), silent, talcs::AudioFormatIO::WAV);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(std::all_of(silent.cbegin(), silent.cend(),
                        [](float sample) { return std::abs(sample) < 1e-6f; }));
    QVERIFY(runtime().history().undo(commandContext()));
    QVERIFY(runtime().history().undo(commandContext()));
    QVERIFY(runtime().history().undo(commandContext()));
    options.insert(QStringLiteral("channel_mode"), QStringLiteral("mono"));

    options.insert(QStringLiteral("format"), QStringLiteral("flac"));
    QVector<float> compressed;
    exportSamples(QStringLiteral("muted.flac"), compressed, talcs::AudioFormatIO::FLAC);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(compressed.size(), muted.size());
    for (qsizetype i = 0; i < compressed.size(); ++i)
        QVERIFY(std::abs(compressed.at(i) - muted.at(i)) <= 1.0f / 8388608.0f);

    QVERIFY(editMix(QStringLiteral("tracks.set_mute"),
                    {
                        {"track_id", secondTrack},
                        {"mute",     false      }
    }));
    QVERIFY(
        editMix(QStringLiteral("tracks.set_gain"), {
                                                       {"track_id", firstTrack},
                                                       {"gain",     12.0      }
    }));
    QVERIFY(
        editMix(QStringLiteral("tracks.set_gain"), {
                                                       {"track_id", secondTrack},
                                                       {"gain",     12.0       }
    }));
    QVERIFY(editMix(QStringLiteral("master.set_gain"), {
                                                           {"gain", 6.0}
    }));
    options.insert(QStringLiteral("format"), QStringLiteral("wav"));
    QVector<float> loud;
    QStringList warnings;
    exportSamples(QStringLiteral("loud-float.wav"), loud, talcs::AudioFormatIO::WAV, &warnings);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(loud.at(middle) > 1.0f);
    QVERIFY(std::abs(loud.at(middle) / mixed.at(middle) - std::pow(10.0, 18.0 / 20.0)) < 1e-5);
    QVERIFY(std::any_of(warnings.cbegin(), warnings.cend(), [](const QString &warning) {
        return warning.startsWith(QStringLiteral("Clipping detected"));
    }));
    while (historyManager->canUndo())
        QVERIFY(runtime().history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeMixChanges);
}

void ApplicationWorkflowTests::separatedAudioExportRejectsCollisionsAndKeepsTrackSignals() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto first = files.filePath(QStringLiteral("first.wav"));
    const auto second = files.filePath(QStringLiteral("second.wav"));
    QVERIFY(writeAudio(first, QVector<float>(48000, 0.125f)));
    QVERIFY(writeAudio(second, QVector<float>(48000, 0.25f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Voice"), first),
                       audioTrack(QStringLiteral("Voice"), second)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    const auto releaseAudio = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    QVERIFY(runtime().timeline().setTempo(commandContext(), 0, 120));
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto version = runtime().documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto outputDirectory = files.filePath(QStringLiteral("output"));
    QVERIFY(QDir().mkpath(outputDirectory));
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard guard;
    Automation::AdmissionController admission;
    QVERIFY(guard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, guard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    QJsonObject arguments{
        {"document_id", version.documentId.toString()                                     },
        {"path",        QDir(outputDirectory).filePath(QStringLiteral("${trackName}.wav"))},
        {"options",     QJsonObject{{"format", "wav"},
                                {"sample_rate", 48000},
                                {"channel_mode", "mono"},
                                {"mixing_mode", "separated"},
                                {"source", "all"}}                     }
    };
    const auto preview = registry.invoke(QStringLiteral("exports.audio.preview"), arguments);
    QVERIFY2(preview, qPrintable(preview ? QString{} : preview.getError().message));
    const auto targets = preview.get().value("plan").toObject().value("targets").toArray();
    QCOMPARE(targets.size(), 2);
    QCOMPARE(targets[0], targets[1]);
    arguments.insert(QStringLiteral("overwrite_policy"), QStringLiteral("reject"));
    const auto rejected = registry.invoke(QStringLiteral("exports.audio.start"), arguments);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::InvalidArgument);
    AudioExporter exporter(nullptr);
    AudioExporterConfig config;
    config.setFileDirectory(outputDirectory);
    config.setFileName(QStringLiteral("${trackName}.wav"));
    config.setMixingOption(AudioExporterConfig::MO_Separated);
    exporter.setConfig(config);
    QVERIFY(exporter.warning().testFlag(AudioExporter::W_DuplicatedFile));
    QCOMPARE(exporter.exec(), AudioExporter::R_Fail);
    config.setMixingOption(AudioExporterConfig::MO_Mixed);
    config.setSourceOption(AudioExporterConfig::SO_Custom);
    config.setFileName(QStringLiteral("empty.wav"));
    exporter.setConfig(config);
    QVERIFY(exporter.warning().testFlag(AudioExporter::W_NoFile));
    QCOMPARE(exporter.exec(), AudioExporter::R_Fail);
    QVERIFY(QDir(outputDirectory).entryList(QDir::Files).isEmpty());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(runtime().documentVersion(), version);

#ifndef Q_OS_WIN
    // QFile::link creates shortcuts on Windows, but symbolic links on Unix.
    const auto alias = QDir(outputDirectory).filePath(QStringLiteral("alias.wav"));
    QVERIFY(QFile::link(first, alias));
    auto linked = arguments;
    linked.insert(QStringLiteral("path"), alias);
    const auto linkPreview = registry.invoke(QStringLiteral("exports.audio.preview"), linked);
    QVERIFY(!linkPreview);
    QCOMPARE(linkPreview.getError().code, Automation::AutomationErrorCode::InvalidArgument);
    QVERIFY(QFile::remove(alias));

    const auto nested = QDir(outputDirectory).filePath(QStringLiteral("nested"));
    QVERIFY(QFile::link(files.path(), nested));
    Automation::AudioExportConfigDto escaped;
    escaped.fileDirectory = outputDirectory;
    escaped.fileName = QStringLiteral("nested/${trackIndex}.wav");
    escaped.mixingOption = AudioExporterConfig::MO_Separated;
    const auto outside = runtime().audioExports().start(commandContext(), escaped, {});
    QVERIFY(!outside);
    QCOMPARE(outside.getError().code, Automation::AutomationErrorCode::InvalidArgument);
    QVERIFY(QFile::remove(nested));
#endif

    arguments.insert(
        QStringLiteral("path"),
        QDir(outputDirectory).filePath(QStringLiteral("${trackIndex}-${trackName}.wav")));
    const auto accepted = registry.invoke(QStringLiteral("exports.audio.start"), arguments);
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    const auto taskId = Automation::TaskId::fromString(accepted.get().value("task_id").toString());
    QVERIFY(!taskId.isNull());
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), version.documentId, taskId), 10000);
    const auto task = runtime().tasks().getTask(version.documentId, taskId);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QCOMPARE(QDir(outputDirectory).entryList(QDir::Files, QDir::Name),
             QStringList({QStringLiteral("1-Voice.wav"), QStringLiteral("2-Voice.wav")}));
    QVector<float> middleSamples;
    for (int index = 1; index <= 2; ++index) {
        QFile file(QDir(outputDirectory).filePath(QStringLiteral("%1-Voice.wav").arg(index)));
        QVERIFY(file.open(QIODevice::ReadOnly));
        talcs::AudioFormatIO decoder(&file);
        QVERIFY2(decoder.open(talcs::AbstractAudioFormatIO::Read),
                 qPrintable(decoder.errorString()));
        QCOMPARE(decoder.majorFormat(), talcs::AudioFormatIO::WAV);
        QCOMPARE(decoder.sampleRate(), 48000.0);
        QCOMPARE(decoder.channelCount(), 1);
        QCOMPARE(decoder.length(), qint64{48000});
        QVector<float> samples(decoder.length());
        QCOMPARE(decoder.read(samples.data(), samples.size()), qint64(samples.size()));
        QVERIFY(std::all_of(samples.cbegin(), samples.cend(),
                            [](float sample) { return std::isfinite(sample); }));
        middleSamples.append(samples.at(samples.size() / 2));
    }
    QVERIFY(middleSamples[0] > 0.05f);
    QVERIFY(std::abs(middleSamples[1] / middleSamples[0] - 2.0f) < 1e-5f);
    QCOMPARE(runtime().documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
}

void ApplicationWorkflowTests::encodedAudioExportsProduceReadableFiles_data() {
    QTest::addColumn<int>("majorFormat");
    QTest::addColumn<QString>("extension");
    QTest::addColumn<int>("fileType");
    QTest::addColumn<int>("formatOption");
    QTest::addColumn<int>("subtype");
    QTest::addColumn<double>("quantizationStep");
    QTest::newRow("vorbis") << int(talcs::AudioFormatIO::OGG) << QStringLiteral("ogg")
                            << int(AudioExporterConfig::FT_OggVorbis) << -1 << 0 << 0.0;
    QTest::newRow("mp3") << int(talcs::AudioFormatIO::MPEG) << QStringLiteral("mp3")
                         << int(AudioExporterConfig::FT_Mp3) << -1 << 0 << 0.0;
    QTest::newRow("wav-24-bit") << int(talcs::AudioFormatIO::WAV) << QStringLiteral("wav")
                                << int(AudioExporterConfig::FT_Wav) << 1
                                << int(talcs::AudioFormatIO::PCM_24) << 1.0 / 8388608.0;
    QTest::newRow("wav-unsigned-8-bit") << int(talcs::AudioFormatIO::WAV) << QStringLiteral("wav")
                                        << int(AudioExporterConfig::FT_Wav) << 3
                                        << int(talcs::AudioFormatIO::PCM_U8) << 1.0 / 128.0;
    QTest::newRow("flac-16-bit") << int(talcs::AudioFormatIO::FLAC) << QStringLiteral("flac")
                                 << int(AudioExporterConfig::FT_Flac) << 1
                                 << int(talcs::AudioFormatIO::PCM_16) << 1.0 / 32768.0;
    QTest::newRow("flac-signed-8-bit") << int(talcs::AudioFormatIO::FLAC) << QStringLiteral("flac")
                                       << int(AudioExporterConfig::FT_Flac) << 2
                                       << int(talcs::AudioFormatIO::PCM_S8) << 1.0 / 128.0;
}

void ApplicationWorkflowTests::encodedAudioExportsProduceReadableFiles() {
    QFETCH(int, majorFormat);
    QFETCH(QString, extension);
    QFETCH(int, fileType);
    QFETCH(int, formatOption);
    QFETCH(int, subtype);
    QFETCH(double, quantizationStep);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QVector<float> samples(48000);
    for (int index = 0; index < samples.size(); ++index)
        samples[index] = float(0.25 * std::sin(2 * std::numbers::pi * 440 * index / 48000.0));
    const auto input = files.filePath(QStringLiteral("source.wav"));
    QVERIFY(writeAudio(input, samples));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Tone"), input)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    const auto releaseAudio = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    QVERIFY(runtime().timeline().setTempo(commandContext(), 0, 120));
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto before = runtime().documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    QVERIFY(fileGuard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, fileGuard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    const auto output = files.filePath(QStringLiteral("encoded.") + extension);
    Automation::TaskId taskId;
    if (formatOption < 0) {
        const auto accepted = registry.invoke(
            QStringLiteral("exports.audio.start"),
            {
                {QStringLiteral("document_id"),      before.documentId.toString()},
                {QStringLiteral("path"),             output                      },
                {QStringLiteral("overwrite_policy"), QStringLiteral("reject")    },
                {QStringLiteral("options"),
                 QJsonObject{{QStringLiteral("format"), extension},
                             {QStringLiteral("sample_rate"), 48000},
                             {QStringLiteral("channel_mode"), QStringLiteral("mono")},
                             {QStringLiteral("mixing_mode"), QStringLiteral("mixed")},
                             {QStringLiteral("source"), QStringLiteral("all")}}  }
        });
        QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
        taskId = Automation::TaskId::fromString(accepted.get().value("task_id").toString());
    } else {
        Automation::AudioExportConfigDto config;
        config.fileDirectory = files.path();
        config.fileName = QStringLiteral("encoded.") + extension;
        config.fileType = fileType;
        config.formatOption = formatOption;
        config.sampleRate = 48000;
        config.mono = true;
        const auto accepted = runtime().audioExports().start(commandContext(), config, {});
        QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
        taskId = accepted.get().taskId;
    }
    QVERIFY(!taskId.isNull());
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), before.documentId, taskId), 10000);
    const auto task = runtime().tasks().getTask(before.documentId, taskId);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QFile file(output);
    QVERIFY(file.open(QIODevice::ReadOnly));
    talcs::AudioFormatIO decoder(&file);
    QVERIFY2(decoder.open(talcs::AbstractAudioFormatIO::Read), qPrintable(decoder.errorString()));
    QCOMPARE(decoder.majorFormat(), static_cast<talcs::AudioFormatIO::MajorFormat>(majorFormat));
    if (formatOption >= 0)
        QCOMPARE(int(decoder.subtype()), subtype);
    QCOMPARE(decoder.sampleRate(), 48000.0);
    QCOMPARE(decoder.channelCount(), 1);
    const auto duration = double(decoder.length()) / decoder.sampleRate();
    QVERIFY(duration >= 0.95 && duration < 1.1);
    const auto sourceSamples = samples;
    if (formatOption >= 0)
        QCOMPARE(decoder.length(), qint64(sourceSamples.size()));
    samples.resize(decoder.length());
    QCOMPARE(decoder.read(samples.data(), samples.size()), qint64(samples.size()));
    QVERIFY(std::all_of(samples.cbegin(), samples.cend(),
                        [](float sample) { return std::isfinite(sample); }));
    QVERIFY(std::any_of(samples.cbegin(), samples.cend(),
                        [](float sample) { return std::abs(sample) > 0.05f; }));
    if (formatOption >= 0) {
        double maximumError = 0;
        for (int index = samples.size() / 4; index < samples.size() * 3 / 4; ++index)
            maximumError = std::max(maximumError,
                                    double(std::abs(samples.at(index) - sourceSamples.at(index))));
        QVERIFY2(maximumError <= quantizationStep + 1e-5,
                 qPrintable(QStringLiteral("Decoded signal error: %1").arg(maximumError)));
    }
    std::unique_ptr<DecodeAudioTask> waveform(AudioFilePreparer::createPrepareTask(output));
    QVERIFY(waveform && waveform->io);
    static_cast<QRunnable *>(waveform.get())->run();
    QVERIFY2(waveform->success, qPrintable(waveform->errorMessage));
    const auto audioInfo = waveform->result();
    QCOMPARE(audioInfo.frames, qint64(samples.size()));
    QCOMPARE(audioInfo.sampleRate, 48000);
    QCOMPARE(audioInfo.channels, 1);
    QVERIFY(!audioInfo.peakCache.isEmpty() && !audioInfo.peakCacheMipmap.isEmpty());
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
}

void ApplicationWorkflowTests::playbackLoopOwnsTheProjectEnd_data() {
    QTest::addColumn<int>("lastBlock");
    QTest::addColumn<int>("loopEnd");
    QTest::newRow("one-frame-short") << 255 << 960;
    QTest::newRow("boundary-aligned") << 256 << 960;
    QTest::newRow("one-frame-past") << 257 << 960;
    QTest::newRow("loop-includes-trailing-silence") << 256 << 1088;
    QTest::newRow("ordinary-playback-stops") << 256 << 0;
}

void ApplicationWorkflowTests::playbackLoopOwnsTheProjectEnd() {
    QFETCH(int, lastBlock);
    QFETCH(int, loopEnd);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto path = files.filePath(QStringLiteral("loop.wav"));
    QVERIFY(writeAudio(path, QVector<float>(48000, 0.125f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.timeline.setTempos({
        {0, 120.0}
    });
    document.tracks = {audioTrack(QStringLiteral("Loop"), path)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    auto *audio = AudioContext::instance();
    auto *transport = audio->transport();
    const auto readAhead = audio->bufferingReadAheadSize();
    const auto restore = qScopeGuard([&] {
        playbackController->stop();
        audio->preMixer()->close();
        audio->setBufferingReadAheadSize(readAhead);
        playbackController->setPlaybackStartGuard([] { return false; });
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    audio->setBufferingReadAheadSize(0);
    QVERIFY(audio->preMixer()->open(512, 48000));
    playbackController->setPlaybackStartGuard([] { return true; });
    QCOMPARE(context->m_appModel->projectLengthInTicks(), 960);
    if (loopEnd)
        QVERIFY(runtime().playback().setLoop(commandContext(), {true, 832, loopEnd - 832}));
    QVERIFY(runtime().playback().seek(commandContext(), 832));
    QVERIFY(runtime().playback().play(commandContext()));
    QTRY_COMPARE_WITH_TIMEOUT(transport->bufferingCounter(), 0, 5000);
    // At 120 BPM this leaves 6400 frames until the last clip ends.
    talcs::AudioBuffer buffer(2, 512);
    for (int block = 0; block < 12; ++block)
        QCOMPARE(readPlaybackBlock(audio, buffer, 512), qint64{512});
    QCOMPARE(readPlaybackBlock(audio, buffer, lastBlock), qint64(lastBlock));
    if (!loopEnd) {
        QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Stopped);
        return;
    }
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Playing);
    QVERIFY(playbackController->position() < loopEnd);
    if (loopEnd > 960) {
        for (int block = 0; block < 12; ++block)
            QCOMPARE(readPlaybackBlock(audio, buffer, 512), qint64{512});
        QCOMPARE(readPlaybackBlock(audio, buffer, 256), qint64{256});
    }
    QCOMPARE(readPlaybackBlock(audio, buffer, 512), qint64{512});
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Playing);
    QCOMPARE(transport->position(), qint64{41600 + 512 + lastBlock - 256});
    QVERIFY(buffer.sample(0, 128) > 0.05f);
}

void ApplicationWorkflowTests::trimmedVoiceUsesClipRelativeSamples_data() {
    QTest::addColumn<int>("start");
    QTest::addColumn<int>("materialOffset");
    QTest::addColumn<int>("visibleStart");
    QTest::newRow("trim-after-tempo-change") << 1920 << 48000 << 144000;
    QTest::newRow("trim-spans-tempo-change") << 1680 << 36000 << 120000;
    QTest::newRow("trim-before-tempo-change") << 0 << 24000 << 24000;
    QTest::newRow("negative-material-origin") << -240 << 24000 << 12000;
}

void ApplicationWorkflowTests::trimmedVoiceUsesClipRelativeSamples() {
    QFETCH(int, start);
    QFETCH(int, materialOffset);
    QFETCH(int, visibleStart);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.timeline.setTempos({
        {0,    120.0},
        {1920, 60.0 }
    });
    auto track = Automation::trackDraftDto(*context->m_appModel->tracks().first());
    auto &draft = track.clips.first();
    draft.properties.start = start;
    draft.properties.clipStart = 480;
    draft.properties.clipLen = 480;
    draft.notes.first().localStart = 0;
    draft.notes.first().length = 960;
    document.tracks = {track};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    auto *audio = AudioContext::instance();
    const auto readAhead = audio->bufferingReadAheadSize();
    const auto restore = qScopeGuard([&] {
        playbackController->stop();
        audio->preMixer()->close();
        audio->setBufferingReadAheadSize(readAhead);
        playbackController->setPlaybackStartGuard([] { return false; });
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    auto *voice =
        qobject_cast<SingingClip *>(*context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(voice);
    voice->reSegment(document.timeline);
    QCOMPARE(voice->pieces().size(), 1);
    auto *rendered = voice->pieces().first();
    rendered->paddingStartMs = 0;
    QCOMPARE(rendered->localStartTick(document.timeline), 0);
    QVector<float> signal(96000, 0.0f);
    std::fill_n(signal.begin() + materialOffset + 64, 64, 0.75f);
    rendered->audioPath = files.filePath(QStringLiteral("marker.wav"));
    QVERIFY(writeAudio(rendered->audioPath, signal));
    rendered->acousticInferStatus = Success;
    audio->setBufferingReadAheadSize(0);
    QVERIFY(audio->preMixer()->open(256, 48000));
    playbackController->setPlaybackStartGuard([] { return true; });
    QVERIFY(runtime().playback().seek(commandContext(), start + 480));
    QVERIFY(runtime().playback().play(commandContext()));
    QTRY_COMPARE_WITH_TIMEOUT(audio->transport()->bufferingCounter(), 0, 5000);
    talcs::AudioBuffer buffer(2, 256);
    QCOMPARE(readPlaybackBlock(audio, buffer, 256), qint64{256});
    QVERIFY(std::abs(buffer.sample(0, 32)) < 1e-5f);
    QVERIFY(buffer.sample(0, 96) > 0.1f);
    QVERIFY(runtime().playback().stop(commandContext()));

    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("trimmed.wav");
    config.fileDirectory = files.path();
    config.sampleRate = 48000;
    config.mono = true;
    const auto accepted = runtime().audioExports().start(commandContext(), config, {});
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 10000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    const auto samples = readMonoWave(files.filePath(config.fileName));
    QVERIFY(samples.size() > visibleStart + 128);
    const auto marker =
        std::find_if(samples.cbegin(), samples.cend(), [](float sample) { return sample > 0.1f; });
    QCOMPARE(std::distance(samples.cbegin(), marker), visibleStart + 64);
}

void ApplicationWorkflowTests::trimmedVoiceRequiresOnlyAudiblePieces_data() {
    QTest::addColumn<int>("firstEnd");
    QTest::addColumn<int>("lastStart");
    QTest::addColumn<QString>("edgeState");
    QTest::addColumn<bool>("succeeds");
    QTest::newRow("hidden-failures") << 864 << 3120 << QStringLiteral("failed") << true;
    QTest::newRow("hidden-missing-cache") << 864 << 3120 << QStringLiteral("missing") << true;
    QTest::newRow("hidden-pending") << 864 << 3120 << QStringLiteral("pending") << true;
    QTest::newRow("one-tick-tail") << 865 << 3120 << QStringLiteral("failed") << false;
    QTest::newRow("leading-phoneme") << 864 << 2112 << QStringLiteral("missing") << false;
    QTest::newRow("preserve-tail-and-lead") << 865 << 2112 << QStringLiteral("ready") << true;
    QTest::newRow("dirty-hidden-piece") << 864 << 3120 << QStringLiteral("dirty") << false;
    QTest::newRow("new-unsegmented-note") << 864 << 3120 << QStringLiteral("insert") << false;
    QTest::newRow("untrimmed-unsegmented-note")
        << 864 << 3120 << QStringLiteral("insert-full") << false;
    QTest::newRow("trim-changed-at-ready") << 864 << 3120 << QStringLiteral("reveal") << false;
}

void ApplicationWorkflowTests::trimmedVoiceRequiresOnlyAudiblePieces() {
    QFETCH(int, firstEnd);
    QFETCH(int, lastStart);
    QFETCH(QString, edgeState);
    QFETCH(bool, succeeds);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.timeline.setTempos({
        {0, 120.0}
    });
    auto track = Automation::trackDraftDto(*context->m_appModel->tracks().first());
    auto &draft = track.clips.first();
    draft.properties.length = 3840;
    const bool fullClip = edgeState == QStringLiteral("insert-full");
    draft.properties.clipStart = fullClip ? 0 : 960;
    draft.properties.clipLen = fullClip ? draft.properties.length : 960;
    // Trimmed clips expose [960, 1920). The first phrase extends 100 ms (96 ticks)
    // past its note. The last phrase starts 300 ms (288 ticks) before its note.
    Automation::NoteDraftDto middle;
    middle.localStart = 1200;
    middle.length = 240;
    middle.keyIndex = 60;
    middle.lyric = QStringLiteral("a");
    middle.language = QStringLiteral("eng");
    PhonemeName onset;
    onset.name = middle.lyric;
    onset.language = middle.language;
    onset.isOnset = true;
    middle.phonemes.nameSeq.original = {onset};
    middle.phonemes.offsetSeq.original = {0};
    auto first = middle;
    first.localStart = 480;
    first.length = firstEnd - first.localStart;
    auto last = middle;
    last.localStart = lastStart;
    last.lyric = QStringLiteral("sa");
    auto consonant = onset;
    consonant.name = QStringLiteral("s");
    consonant.isOnset = false;
    last.phonemes.nameSeq.original = {consonant, onset};
    last.phonemes.offsetSeq.original = {-300, 0};
    draft.notes = {first, middle, last};
    document.tracks = {track};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    const auto release = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    auto *voice =
        qobject_cast<SingingClip *>(*context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(voice);
    voice->reSegment(document.timeline);
    QCOMPARE(voice->pieces().size(), 3);
    QCOMPARE(voice->pieces().first()->localEndTick(document.timeline), firstEnd + 96);
    QCOMPARE(voice->pieces().last()->localStartTick(document.timeline), lastStart - 288);
    const auto signal = files.filePath(QStringLiteral("signal.wav"));
    QVERIFY(writeAudio(signal, QVector<float>(48000, 0.5f)));
    auto *center = voice->pieces().at(1);
    center->audioPath = signal;
    center->acousticInferStatus = Success;
    for (auto *edge : {voice->pieces().first(), voice->pieces().last()}) {
        if (edgeState == QStringLiteral("pending"))
            continue;
        if (edgeState == QStringLiteral("failed") || edgeState == QStringLiteral("reveal")) {
            edge->acousticInferStatus = Failed;
            continue;
        }
        edge->audioPath = edgeState == QStringLiteral("missing")
                              ? files.filePath(QStringLiteral("missing.wav"))
                              : signal;
        edge->acousticInferStatus = Success;
        edge->dirty = edgeState == QStringLiteral("dirty");
    }
    const Automation::ClipId voiceId(voice->id());
    if (fullClip || edgeState == QStringLiteral("insert")) {
        auto added = middle;
        added.localStart = 1680;
        added.length = 96;
        QVERIFY(runtime().notes().insertNotes(commandContext(), voiceId, {added}));
    }
    Automation::AudioExportObserver observer;
    if (edgeState == QStringLiteral("reveal")) {
        observer.inferenceProgress = [this, voiceId](double ratio) {
            if (ratio == 1.0)
                QVERIFY(runtime().project().resizeClipLeft(commandContext(), voiceId, 864));
        };
    }
    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("trim.wav");
    config.fileDirectory = files.path();
    config.sampleRate = 48000;
    config.mono = true;
    const auto accepted = runtime().audioExports().start(commandContext(), config, {}, observer);
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 10000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    const auto target = files.filePath(config.fileName);
    if (!succeeds) {
        if (edgeState == QStringLiteral("reveal"))
            QCOMPARE(voice->clipStart(), 864);
        QCOMPARE(task.get().state, Automation::AutomationTaskState::Failed);
        QVERIFY(task.get().error && task.get().error->message.contains(voice->name()));
        QVERIFY(!QFileInfo::exists(target));
        return;
    }
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    const auto samples = readMonoWave(target);
    QCOMPARE(samples.size(), 96000);
    QVERIFY(samples.at(65000) > 0.1f);
    if (edgeState == QStringLiteral("ready")) {
        QVERIFY(std::abs(samples.at(47999)) < 1e-5f);
        QVERIFY(samples.at(48025) > 0.1f);
        QVERIFY(samples.at(94000) > 0.1f);
    }
}

void ApplicationWorkflowTests::controlledPlaybackLoopsAndBuffers() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto path = files.filePath(QStringLiteral("playback.wav"));
    QVERIFY(writeAudio(path, QVector<float>(48000, 0.125f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Playback"), path)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    QVERIFY(runtime().timeline().setTempo(commandContext(), 0, 120));
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    Automation::PublicAutomationRegistry registry(runtime(), access, fileGuard, admission);
    const auto version = runtime().documentVersion();
    const QJsonObject query{
        {"document_id", version.documentId.toString()}
    };
    const auto invokePlayback = [&](const QString &method, QJsonObject arguments = {}) {
        arguments.insert(QStringLiteral("document_id"), version.documentId.toString());
        return registry.invoke(method, arguments);
    };
    const auto timeline = registry.invoke(QStringLiteral("timeline.get"), query);
    QVERIFY2(timeline, qPrintable(timeline ? QString{} : timeline.getError().message));
    const auto tempos = timeline.get()
                            .value(QStringLiteral("snapshot"))
                            .toObject()
                            .value(QStringLiteral("tempos"))
                            .toArray();
    QVERIFY(!tempos.isEmpty());
    QCOMPARE(tempos.first().toObject().value(QStringLiteral("tick")).toInt(), 0);
    QCOMPARE(tempos.first().toObject().value(QStringLiteral("tempo")).toDouble(), 120.0);
    auto *audio = AudioContext::instance();
    auto *transport = audio->transport();
    const auto readAheadSize = audio->bufferingReadAheadSize();
    const auto playheadBehavior = AudioSettings::playheadBehavior();
    AudioSettings::setPlayheadBehavior(0);
    QCOMPARE(AudioSettings::playheadBehavior(), 0);
    audio->setBufferingReadAheadSize(0);
    QVERIFY(audio->preMixer()->open(256, 48000));
    // The test supplies the audio callback; the external device prerequisite is replaced.
    playbackController->setPlaybackStartGuard([] { return true; });
    const auto noLoopRange = transport->loopingRange();
    bool bufferHeld = false;
    const auto restore = qScopeGuard([&] {
        if (bufferHeld)
            transport->releaseBuffering();
        playbackController->stop();
        transport->pause();
        audio->preMixer()->close();
        audio->setBufferingReadAheadSize(readAheadSize);
        playbackController->setPlaybackStartGuard([] { return false; });
        AudioSettings::setPlayheadBehavior(playheadBehavior);
    });
    const auto loop = registry.invoke(QStringLiteral("playback.set_loop"),
                                      {
                                          {"document_id",   version.documentId.toString()        },
                                          {"base_revision", static_cast<qint64>(version.revision)},
                                          {"start",         480                                  },
                                          {"end",           720                                  }
    });
    QVERIFY2(loop, qPrintable(loop ? QString{} : loop.getError().message));
    QCOMPARE(loop.get()
                 .value(QStringLiteral("playback"))
                 .toObject()
                 .value(QStringLiteral("loop"))
                 .toObject()
                 .value(QStringLiteral("end"))
                 .toInt(),
             720);
    QCOMPARE(transport->loopingRange(), qMakePair(qint64{24000}, qint64{36000}));
    const auto beforePlayback = runtime().documentVersion();
    QVERIFY(invokePlayback(QStringLiteral("playback.seek"), {{"position", 719.0}}));
    QCOMPARE(playbackController->lastPosition(), 719.0);
    QVERIFY(invokePlayback(QStringLiteral("playback.play")));
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Playing);
    talcs::AudioBuffer buffer(2, 256);
    QTRY_COMPARE_WITH_TIMEOUT(transport->bufferingCounter(), 0, 5000);
    QCOMPARE(audio->preMixer()->read(&buffer), qint64{256});
    QCoreApplication::processEvents();
    QCOMPARE(transport->position(), qint64{24206});
    QCOMPARE(playbackController->position(), 484.12);
    QVERIFY(buffer.sample(0, 128) > 0);

    transport->acquireBuffering();
    bufferHeld = true;
    const auto heldPosition = transport->position();
    QCOMPARE(audio->preMixer()->read(&buffer), qint64{256});
    QCOMPARE(transport->position(), heldPosition);
    for (int channel = 0; channel < buffer.channelCount(); ++channel)
        for (qint64 sample = 0; sample < buffer.sampleCount(); ++sample)
            QCOMPARE(buffer.sample(channel, sample), 0.0f);
    transport->releaseBuffering();
    bufferHeld = false;
    QCOMPARE(audio->preMixer()->read(&buffer), qint64{256});
    QCoreApplication::processEvents();
    QCOMPARE(transport->position(), heldPosition + 256);
    QVERIFY(buffer.sample(0, 128) > 0);
    QVERIFY(invokePlayback(QStringLiteral("playback.pause")));
    qint64 pausedFrames = 0;
    std::thread callback([&] { pausedFrames = audio->preMixer()->read(&buffer); });
    callback.join();
    QCOMPARE(pausedFrames, qint64{256});
    QCOMPARE(transport->playbackStatus(), talcs::TransportAudioSource::Paused);
    const auto pausedPosition = transport->position();
    QCOMPARE(audio->preMixer()->read(&buffer), qint64{256});
    QCOMPARE(transport->position(), pausedPosition);
    const auto state = registry.invoke(QStringLiteral("playback.get_state"), query);
    QVERIFY2(state, qPrintable(state ? QString{} : state.getError().message));
    const auto snapshot = state.get().value(QStringLiteral("snapshot")).toObject();
    QCOMPARE(snapshot.value(QStringLiteral("state")).toString(), QStringLiteral("paused"));
    QCOMPARE(snapshot.value(QStringLiteral("position")).toDouble(), playbackController->position());

    QVERIFY(invokePlayback(QStringLiteral("playback.stop")));
    const auto samplePosition = [&](double tick) {
        return qRound64(context->m_appModel->timeline().tickToMs(tick) * transport->sampleRate() /
                        1000.0);
    };
    // Transport positions are quantized to whole audio samples.
    QVERIFY(qAbs(samplePosition(playbackController->position()) -
                 samplePosition(playbackController->lastPosition())) <= 1);
    // Resume before delivering the audio thread's acknowledgment of the previous pause.
    QVERIFY(invokePlayback(QStringLiteral("playback.play")));
    QCoreApplication::sendPostedEvents(audio, QEvent::MetaCall);
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Playing);
    QCOMPARE(audio->preMixer()->read(&buffer), qint64{256});
    QCoreApplication::processEvents();
    QCOMPARE(transport->playbackStatus(), talcs::TransportAudioSource::Playing);
    QVERIFY(buffer.sample(0, 128) > 0);
    QCOMPARE(runtime().documentVersion(), beforePlayback);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto loopVersion = runtime().documentVersion();
    const auto loopModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *loopUndo = HistoryManager::instance()->nextUndoEntry();
    const auto disabled = invokePlayback(
        QStringLiteral("playback.set_loop_enabled"),
        {
            {"base_revision", static_cast<qint64>(loopVersion.revision)},
            {"enabled",       false                                    }
    });
    QVERIFY2(disabled, qPrintable(disabled ? QString{} : disabled.getError().message));
    const auto disabledLoop = disabled.get()
                                  .value(QStringLiteral("playback"))
                                  .toObject()
                                  .value(QStringLiteral("loop"))
                                  .toObject();
    QVERIFY(!disabledLoop.value(QStringLiteral("enabled")).toBool());
    QCOMPARE(disabledLoop.value(QStringLiteral("start")).toInt(), 480);
    QCOMPARE(disabledLoop.value(QStringLiteral("end")).toInt(), 720);
    QCOMPARE(transport->loopingRange(), noLoopRange);
    QCOMPARE(runtime().documentVersion().revision, loopVersion.revision + 1);
    const auto disabledModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto cleared = invokePlayback(
        QStringLiteral("playback.clear_loop"),
        {
            {"base_revision", static_cast<qint64>(runtime().documentVersion().revision)}
    });
    QVERIFY2(cleared, qPrintable(cleared ? QString{} : cleared.getError().message));
    const auto clearedLoop = cleared.get()
                                 .value(QStringLiteral("playback"))
                                 .toObject()
                                 .value(QStringLiteral("loop"))
                                 .toObject();
    QVERIFY(!clearedLoop.value(QStringLiteral("enabled")).toBool());
    QCOMPARE(clearedLoop.value(QStringLiteral("start")).toInt(), 0);
    QCOMPARE(clearedLoop.value(QStringLiteral("end")).toInt(), 0);
    QCOMPARE(transport->loopingRange(), noLoopRange);
    QCOMPARE(runtime().documentVersion().revision, loopVersion.revision + 2);
    QVERIFY(runtime().history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), disabledModel);
    QCOMPARE(transport->loopingRange(), noLoopRange);
    QVERIFY(runtime().history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), loopModel);
    QCOMPARE(transport->loopingRange(), qMakePair(qint64{24000}, qint64{36000}));
    QCOMPARE(HistoryManager::instance()->nextUndoEntry(), loopUndo);
}

void ApplicationWorkflowTests::exportWaitsForResolvedAudio_data() {
    QTest::addColumn<bool>("available");
    QTest::addColumn<bool>("muted");
    QTest::addColumn<bool>("cascade");
    QTest::newRow("resolve-and-decode") << true << false << false;
    QTest::newRow("missing-file") << false << false << false;
    QTest::newRow("explicitly-muted-missing-file") << false << true << false;
    QTest::newRow("retry-missing-sibling") << true << false << true;
    QTest::newRow("retry-mismatched-sibling") << false << false << true;
}

void ApplicationWorkflowTests::exportWaitsForResolvedAudio() {
    QFETCH(bool, available);
    QFETCH(bool, muted);
    QFETCH(bool, cascade);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto candidate = files.filePath(QStringLiteral("source.wav"));
    auto track = audioTrack(QStringLiteral("Accompaniment"),
                            files.filePath(QStringLiteral("old/source.wav")));
    auto &draft = track.clips.first();
    draft.properties.mute = muted;
    draft.audioReferenceDirectory = cascade ? files.filePath(QStringLiteral("old")) : files.path();
    if (available || cascade) {
        QVERIFY(writeAudio(candidate, QVector<float>(48000, 0.25f)));
        QFile source(candidate);
        QVERIFY(source.open(QIODevice::ReadOnly));
        draft.audioPathInfo.sha512 = QString::fromLatin1(
            QCryptographicHash::hash(source.readAll(), QCryptographicHash::Sha512).toHex());
        source.close();
        if (!available)
            QVERIFY(writeAudio(candidate, QVector<float>(48000, 0.5f)));
    }
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {track};
    document.timeline.setTempos({
        {0, 120.0}
    });
    AudioClip *missing = nullptr;
    if (cascade) {
        QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
        missing =
            qobject_cast<AudioClip *>(*context->m_appModel->tracks().first()->clips().begin());
        QVERIFY(missing);
        QTRY_COMPARE_WITH_TIMEOUT(missing->pathStatus(), AudioClip::PathStatus::Missing, 5000);
    }
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(QThreadPool::globalInstance()->activeThreadCount(), 0, 10000);
    TestSupport::ThreadPoolBarrier barrier;
    QTRY_VERIFY_WITH_TIMEOUT(barrier.ready(), 5000);
    if (cascade) {
        // A manual relink retries other files in the directory without changing their
        // Missing placeholder. Export still needs to await either outcome of that retry.
        audioDecodingController->resolveMissingClipsNear(
            files.filePath(QStringLiteral("other.wav")));
        QCOMPARE(audioDecodingController->loadState(missing),
                 AppGlobal::AudioClipLoadState::Missing);
    } else {
        QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    }
    QTRY_VERIFY_WITH_TIMEOUT(!taskManager->tasks().isEmpty(), 5000);
    const auto release = qScopeGuard([&] {
        barrier.resume();
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("delivery.wav");
    config.fileDirectory = files.path();
    config.sampleRate = 48000;
    config.mono = true;
    const auto target = files.filePath(config.fileName);
    const auto waiting = std::make_shared<bool>(false);
    Automation::AudioExportObserver observer;
    observer.inferenceProgress = [waiting](double progress) { *waiting |= progress < 1.0; };
    const auto accepted = runtime().audioExports().start(commandContext(), config, {}, observer);
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    if (!muted) {
        QTRY_VERIFY_WITH_TIMEOUT(*waiting || exportFinished(runtime(), doc, id), 5000);
        QVERIFY(*waiting);
        QVERIFY(!exportFinished(runtime(), doc, id));
        QVERIFY(!QFileInfo::exists(target));
    }
    barrier.resume();
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 10000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    if (!available && !muted) {
        QCOMPARE(task.get().state, Automation::AutomationTaskState::Failed);
        QVERIFY(task.get().error &&
                task.get().error->message.contains(track.clips.first().properties.name));
        QVERIFY(!QFileInfo::exists(target));
        return;
    }
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    const auto samples = readMonoWave(target);
    QCOMPARE(samples.size(), 48000);
    if (muted)
        QVERIFY(std::all_of(samples.cbegin(), samples.cend(), [](float s) { return s == 0.0f; }));
    else
        QVERIFY(samples.at(24000) > 0.1f);
}

void ApplicationWorkflowTests::exportRejectsUnrenderableVoice_data() {
    QTest::addColumn<QString>("problem");
    QTest::newRow("no-singer-for-pending-piece") << QStringLiteral("no-producer");
    QTest::newRow("missing-render-cache") << QStringLiteral("missing");
    QTest::newRow("stale-render-after-edit") << QStringLiteral("stale");
}

void ApplicationWorkflowTests::exportRejectsUnrenderableVoice() {
    QFETCH(QString, problem);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto release = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    if (problem != QStringLiteral("no-producer")) {
        piece->audioPath = files.filePath(QStringLiteral("render.wav"));
        const bool stale = problem == QStringLiteral("stale");
        if (stale)
            QVERIFY(writeAudio(piece->audioPath, QVector<float>(48000, 0.25f)));
        piece->acousticInferStatus = Success;
        piece->dirty = stale;
    }
    Automation::AudioExportConfigDto config;
    config.fileDirectory = files.path();
    config.fileName = QStringLiteral("voice.wav");
    config.sourceOption = AudioExporterConfig::SO_Custom;
    config.sources = {0};
    const auto accepted = runtime().audioExports().start(commandContext(), config, {});
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 5000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    QCOMPARE(task.get().state, Automation::AutomationTaskState::Failed);
    QVERIFY(task.get().error && task.get().error->message.contains(clip->name()));
    QVERIFY(!QFileInfo::exists(files.filePath(config.fileName)));
}

void ApplicationWorkflowTests::exportRecoversCanceledInferenceAndIgnoresUnselectedFailures() {
    prepareVoicebankTarget();
    if (QTest::currentTestFailed())
        return;
    const QPointer<InferPiece> target(piece);
    inferController->startPendingAcousticInference();
    QTRY_VERIFY_WITH_TIMEOUT(
        target && target->acousticInferStatus == Success && taskManager->tasks().isEmpty(), 15000);
    const auto services = Automation::createPublicAutomationHostServices(
        runtime(), context->m_appModel, &SynthrtEngine::instance());
    const auto started = services.startInference({
        .command = commandContext(),
        .scope = {{"kind", "clip"}, {"clip_ids", QJsonArray{clip->id()}}},
        .stages = {QStringLiteral("acoustic")},
    });
    QVERIFY(started);
    QVERIFY(runtime().tasks().cancelTask(commandContext(), started.get().taskId));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QVERIFY(target && target->audioPath.isEmpty());
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Stopped);
    otherClip->reSegment(context->m_appModel->timeline());
    QVERIFY(!otherClip->pieces().isEmpty());
    otherClip->pieces().first()->acousticInferStatus = Failed;

    QTemporaryDir files;
    QVERIFY(files.isValid());
    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("voice.wav");
    config.fileDirectory = files.path();
    config.sourceOption = AudioExporterConfig::SO_Custom;
    config.sources = {0};
    config.mono = true;
    const auto accepted = runtime().audioExports().start(commandContext(), config, {});
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 15000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QVERIFY(target && target->acousticInferStatus == Success);
    QVERIFY(!readMonoWave(files.filePath(config.fileName)).isEmpty());
    QCOMPARE(runtime().tasks().getTask(doc, started.get().taskId).get().state,
             Automation::AutomationTaskState::Canceled);
    QCOMPARE(otherClip->pieces().first()->acousticInferStatus.get(), Failed);
}

void ApplicationWorkflowTests::exportWaitsForInitialWordConversion() {
    prepareVoicebankTarget();
    if (QTest::currentTestFailed())
        return;
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    auto track = Automation::trackDraftDto(*context->m_appModel->tracks().first());
    auto &word = track.clips.first().notes.first();
    word.phonemes = {};
    word.pronunciation = {};
    word.workspace.clear(); // A copied note also carries its saved phonemes.
    document.tracks = {track};
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QTRY_COMPARE_WITH_TIMEOUT(QThreadPool::globalInstance()->activeThreadCount(), 0, 10000);
    TestSupport::ThreadPoolBarrier barrier;
    QTRY_VERIFY_WITH_TIMEOUT(barrier.ready(), 5000);
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    auto *voice =
        qobject_cast<SingingClip *>(*context->m_appModel->tracks().first()->clips().begin());
    QVERIFY(voice);
    QTRY_VERIFY_WITH_TIMEOUT(!taskManager->tasks().isEmpty(), 5000);
    QVERIFY(voice->pieces().isEmpty());
    QCOMPARE(voice->notes().count(), 1);
    QVERIFY((*voice->notes().begin())->phonemeNameSeq().result().isEmpty());
    const auto waiting = std::make_shared<bool>(false);
    Automation::AudioExportObserver observer;
    observer.inferenceProgress = [waiting](double progress) { *waiting |= progress < 1.0; };
    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("voice.wav");
    config.fileDirectory = files.path();
    config.mono = true;
    const auto accepted = runtime().audioExports().start(commandContext(), config, {}, observer);
    QVERIFY(accepted);
    const auto id = accepted.get().taskId;
    const auto doc = accepted.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(*waiting || exportFinished(runtime(), doc, id), 5000);
    QVERIFY(*waiting);
    QVERIFY(!exportFinished(runtime(), doc, id));
    QVERIFY(!QFileInfo::exists(files.filePath(config.fileName)));
    barrier.resume();
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 15000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QVERIFY(!voice->pieces().isEmpty());
    QCOMPARE(voice->pieces().first()->acousticInferStatus.get(), Success);
    QVERIFY(!readMonoWave(files.filePath(config.fileName)).isEmpty());
}

void ApplicationWorkflowTests::audioExportNeverOverwritesWithoutConfirmation() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto sourcePath = files.filePath(QStringLiteral("source.wav"));
    QVERIFY(writeAudio(sourcePath, QVector<float>(48000, 0.125f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Voice"), sourcePath)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    const auto release = qScopeGuard([&] {
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    AudioExporter exporter(nullptr);
    AudioExporterConfig config;
    config.setFileDirectory(files.path());
    config.setFileName(QStringLiteral("delivery.wav"));
    exporter.setConfig(config);
    QVERIFY(!exporter.warning().testFlag(AudioExporter::W_WillOverwrite));
    QFile output(files.filePath(config.fileName()));
    QVERIFY(output.open(QIODevice::WriteOnly));
    QCOMPARE(output.write("keep"), qint64{4});
    output.close();
    QCOMPARE(exporter.exec(), AudioExporter::R_Fail);
    exporter.setConfig(config);
    QVERIFY(exporter.warning().testFlag(AudioExporter::W_WillOverwrite));
    QCOMPARE(exporter.exec(), AudioExporter::R_Fail);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), QByteArrayLiteral("keep"));
}

void ApplicationWorkflowTests::cancelingAudioExportPreservesExistingFilesAndMixer() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto sourcePath = files.filePath(QStringLiteral("source.wav"));
    QVERIFY(writeAudio(sourcePath, QVector<float>(48000, 0.125f)));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.tracks = {audioTrack(QStringLiteral("Cancelable render"), sourcePath)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    QVERIFY(runtime().timeline().setTempo(commandContext(), 0, 120));
    const auto before = runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto outputPath = files.filePath(QStringLiteral("delivery.wav"));
    const QByteArray originalContents("Previously published audio");
    {
        QFile output(outputPath);
        QVERIFY(output.open(QIODevice::WriteOnly));
        QCOMPARE(output.write(originalContents), qint64(originalContents.size()));
    }

    auto *mixer = AudioContext::instance()->preMixer();
    QVERIFY(mixer->open(512, 48000));
    const auto closeMixer = qScopeGuard([mixer] { mixer->close(); });
    Automation::AudioExportConfigDto config;
    config.fileDirectory = files.path();
    config.fileName = QStringLiteral("delivery.wav");
    config.sampleRate = 44100;
    config.mono = true;
    bool cancelRequested = false;
    bool temporaryOutputObserved = false;
    Automation::TaskId taskId;
    Automation::AudioExportObserver observer;
    observer.progress = [&](const double progress, int) {
        if (cancelRequested || progress <= 0.0 || progress >= 1.0)
            return;
        temporaryOutputObserved =
            !QDir(files.path())
                 .entryList({QStringLiteral("*.exporting")}, QDir::Files | QDir::Hidden)
                 .isEmpty();
        cancelRequested = true;
        runtime().automationTasks().requestCancel(before.documentId, taskId);
    };
    const auto accepted = runtime().audioExports().start(commandContext(), config,
                                                         {.allowOverwrite = true}, observer);
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    taskId = accepted.get().taskId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), before.documentId, taskId), 10000);
    const auto result = runtime().tasks().getTask(before.documentId, taskId);
    QVERIFY(result);
    QVERIFY(runtime().audioExports().cleanup(commandContext(), taskId));
    QVERIFY(cancelRequested);
    QVERIFY(temporaryOutputObserved);
    QCOMPARE(result.get().state, Automation::AutomationTaskState::Canceled);
    QFile output(outputPath);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), originalContents);
    QVERIFY(QDir(files.path())
                .entryList({QStringLiteral("*.exporting")}, QDir::Files | QDir::Hidden)
                .isEmpty());
    QVERIFY(mixer->isOpen());
    QCOMPARE(mixer->bufferSize(), qint64{512});
    QCOMPARE(mixer->sampleRate(), 48000.0);
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
}

void ApplicationWorkflowTests::offlineExportDoesNotShareThePlaybackGraph() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto path = files.filePath(QStringLiteral("pulses.wav"));
    QVector<float> pulses(48000, 0);
    std::fill_n(pulses.begin() + 9600, 1200, 0.25f);
    std::fill_n(pulses.begin() + 38400, 1200, 0.75f);
    QVERIFY(writeAudio(path, pulses));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    document.timeline.setTempos({
        {0, 120.0}
    });
    document.tracks = {audioTrack(QStringLiteral("Pulses"), path)};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    auto *audio = AudioContext::instance();
    auto *mixer = audio->preMixer();
    const auto readAhead = audio->bufferingReadAheadSize();
    const auto release = qScopeGuard([&] {
        playbackController->stop();
        mixer->close();
        audio->setBufferingReadAheadSize(readAhead);
        playbackController->setPlaybackStartGuard([] { return false; });
        runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
    });
    audio->setBufferingReadAheadSize(0);
    QVERIFY(mixer->open(256, 48000));
    playbackController->setPlaybackStartGuard([] { return true; });
    Automation::AudioExportConfigDto config;
    config.fileDirectory = files.path();
    config.fileName = QStringLiteral("baseline.wav");
    config.sampleRate = 44100;
    config.mono = true;
    const auto baseline = runtime().audioExports().start(commandContext(), config, {});
    QVERIFY(baseline);
    const auto doc = baseline.get().document.documentId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, baseline.get().taskId), 10000);
    const auto reference = readMonoWave(files.filePath(config.fileName));
    QCOMPARE(reference.size(), 44100);
    QVERIFY(reference.at(35500) > 0.1f);

    QObject observer;
    int resumed = 0;
    connect(audio, &AudioContext::exportingChanged, &observer, [&](bool exporting) {
        if (!exporting)
            return;
        QVERIFY(runtime().documentBusy(doc));
        runtime().whenDocumentIdle(doc, &observer, [&] { ++resumed; });
        QCOMPARE(resumed, 0);
    });
    bool changedPlayback = false;
    Automation::AudioExportObserver progress;
    progress.progress = [&, guard = QPointer<QObject>(&observer)](double ratio, int) {
        if (!guard || changedPlayback || ratio <= 0 || ratio >= 1)
            return;
        changedPlayback = true;
        QVERIFY(audio->isExporting());
        QCOMPARE(resumed, 0);
        QCOMPARE(mixer->bufferSize(), qint64{256});
        QCOMPARE(mixer->sampleRate(), 48000.0);
        // Reopen the live mixer as a device switch would, with no physical device required.
        QVERIFY(mixer->open(128, 32000));
        auto control = commandContext();
        control.source = Automation::InvocationSource::PublicJsonRpc;
        QVERIFY(runtime().playback().seek(control, 480));
        QVERIFY(runtime().playback().play(control));
        talcs::AudioBuffer block(2, 128);
        QCOMPARE(readPlaybackBlock(audio, block, 128), qint64{128});
        QVERIFY(runtime().playback().pause(control));
        QCOMPARE(resumed, 0);
    };
    config.fileName = QStringLiteral("concurrent.wav");
    const auto concurrent = runtime().audioExports().start(commandContext(), config, {}, progress);
    QVERIFY(concurrent);
    const auto id = concurrent.get().taskId;
    QTRY_VERIFY_WITH_TIMEOUT(exportFinished(runtime(), doc, id), 10000);
    const auto task = runtime().tasks().getTask(doc, id);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QVERIFY(changedPlayback);
    QVERIFY(!audio->isExporting());
    QTRY_COMPARE_WITH_TIMEOUT(resumed, 1, 5000);
    QCOMPARE(readMonoWave(files.filePath(config.fileName)), reference);
    QCOMPARE(mixer->bufferSize(), qint64{128});
    QCOMPARE(mixer->sampleRate(), 32000.0);
    QCOMPARE(playbackController->playbackStatus(), PlaybackGlobal::Paused);
    QVERIFY(playbackController->position() > 480.0);
}

void ApplicationWorkflowTests::offlineExportRestoresMixerState_data() {
    QTest::addColumn<bool>("initiallyOpen");
    QTest::newRow("closed-mixer") << false;
    QTest::newRow("open-mixer") << true;
}

void ApplicationWorkflowTests::offlineExportRestoresMixerState() {
    QFETCH(bool, initiallyOpen);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto source = files.filePath(QStringLiteral("source.wav"));
    QVERIFY(TestSupport::ProcessFixture::writeWaveFixture(source));
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.name = QStringLiteral("Audio");
    audio.properties.length = 96;
    audio.properties.clipLen = 96;
    audio.audioPath = source;
    audio.audioInfo.sampleRate = 8000;
    audio.audioInfo.channels = 1;
    audio.audioInfo.frames = 800;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Audio");
    track.clips = {audio};
    document.tracks = {track};
    QVERIFY(runtime().documents().commitNewDocument(commandContext(), document));
    auto *mixer = AudioContext::instance()->preMixer();
    mixer->close();
    const auto closeMixer = qScopeGuard([mixer] { mixer->close(); });
    if (initiallyOpen)
        QVERIFY(mixer->open(512, 48000));
    QCOMPARE(mixer->isOpen(), initiallyOpen);

    Automation::AudioExportConfigDto config;
    config.fileName = QStringLiteral("render.wav");
    config.fileDirectory = files.path();
    config.sampleRate = 44100;
    config.mono = true;
    const auto accepted = runtime().audioExports().start(commandContext(), config, {});
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    const auto terminal = [&] {
        const auto task =
            runtime().tasks().getTask(accepted.get().document.documentId, accepted.get().taskId);
        if (!task)
            return false;
        const auto state = task.get().state;
        return state == Automation::AutomationTaskState::Succeeded ||
               state == Automation::AutomationTaskState::Failed ||
               state == Automation::AutomationTaskState::Canceled;
    };
    QTRY_VERIFY_WITH_TIMEOUT(terminal(), 10000);
    const auto task =
        runtime().tasks().getTask(accepted.get().document.documentId, accepted.get().taskId);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message
                                         : QStringLiteral("Audio export did not succeed")));
    QCOMPARE(mixer->isOpen(), initiallyOpen);
    QCOMPARE(mixer->bufferSize(), initiallyOpen ? qint64{512} : qint64{0});
    QCOMPARE(mixer->sampleRate(), initiallyOpen ? 48000.0 : 0.0);
    QFile output(files.filePath(QStringLiteral("render.wav")));
    QVERIFY(output.open(QIODevice::ReadOnly));
    talcs::AudioFormatIO decoder(&output);
    QVERIFY2(decoder.open(talcs::AbstractAudioFormatIO::Read), qPrintable(decoder.errorString()));
    QCOMPARE(decoder.sampleRate(), 44100.0);
    QCOMPARE(decoder.channelCount(), 1);
    QVERIFY(decoder.length() > 0);
}
