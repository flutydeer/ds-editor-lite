#include "InferTaskCommon.h"
#include "Modules/Inference/Models/GenericInferModel.h"
#include <lite/ProjectModel/InferenceData/InferSpeakerMix.h>

#include <condition_variable>
#include <mutex>
#include <unordered_set>
#include <utility>

#include <QCoreApplication>

namespace Co = srt::svs::Api::Common::L1;

namespace {
    // ModelSet::load uses try_to_lock even for different stages of the same model set.
    std::mutex g_modelLoadMutex;
    // Documents may receive the same stage instance. Only that instance is exclusive.
    std::mutex g_executionMutex;
    std::condition_variable g_stageAvailable;
    std::unordered_set<const srt::svs::Inference *> g_claimedStages;

    bool mapSpeakerName(const std::string &speakerName,
                        const std::map<std::string, std::string> &speakerMapping,
                        std::string &mappedSpeakerName) {
        if (speakerMapping.empty()) {
            mappedSpeakerName = speakerName;
            return true;
        }

        if (const auto it = speakerMapping.find(speakerName); it != speakerMapping.end()) {
            mappedSpeakerName = it->second;
            qDebug() << "mapped speaker" << speakerName << "to" << mappedSpeakerName;
            return true;
        }
        return false;
    }
}

struct ActiveInference::Execution {
    std::shared_ptr<ds::session::ModelSetHandle> session;
    Model model;
    bool claimed = false;

    ~Execution() {
        if (!claimed)
            return;
        {
            std::lock_guard lock(g_executionMutex);
            g_claimedStages.erase(model.inference.get());
        }
        g_stageAvailable.notify_all();
    }
};

ActiveInference::Handle::Handle(ActiveInference &owner, std::shared_ptr<Execution> execution)
    : m_owner(owner), m_execution(std::move(execution)) {
}

const ActiveInference::Model &ActiveInference::Handle::model() const noexcept {
    return m_execution->model;
}

srt::core::Error ActiveInference::recordError(srt::core::Error error) {
    if (error.code() == srt::core::ErrorCode::StaleModelSet)
        m_sessionReplaced.store(true, std::memory_order_release);
    return error;
}

srt::core::Expected<srt::core::NO<srt::core::TaskResult>>
    ActiveInference::Handle::start(const srt::core::NO<srt::core::TaskStartInput> &input) {
    // ModelSet::start requires unloading before reuse. Guard the reusable slot directly,
    // checking the session generation again after any queueing and input preparation.
    if (m_execution->session->isStale()) {
        return m_owner.recordError(
            srt::core::Error(srt::core::ErrorCode::StaleModelSet, "Singer model was replaced"));
    }
    {
        std::lock_guard lock(g_executionMutex);
        if (m_owner.m_stopRequested)
            return srt::core::Error(srt::core::ErrorCode::Aborted, "Inference canceled");
        m_owner.m_running = m_execution;
    }
    auto result = m_execution->model.inference->start(input);
    {
        std::lock_guard lock(g_executionMutex);
        m_owner.m_running.reset();
    }
    if (!result)
        return m_owner.recordError(result.takeError());
    return result;
}

srt::core::Expected<ActiveInference::Handle>
    ActiveInference::acquire(const std::shared_ptr<ds::session::ModelSetHandle> &handle,
                             ds::infer::StageKind kind) {
    if (!handle) {
        return srt::core::Error(srt::core::ErrorCode::InferenceNotInitialized,
                                "ActiveInference::acquire: null ModelSetHandle");
    }
    auto execution = std::make_shared<Execution>();
    execution->session = handle;
    {
        std::lock_guard loadLock(g_modelLoadMutex);
        {
            std::lock_guard lock(g_executionMutex);
            if (m_stopRequested)
                return srt::core::Error(srt::core::ErrorCode::Aborted, "Inference canceled");
        }
        if (handle->isStale()) {
            return recordError(
                srt::core::Error(srt::core::ErrorCode::StaleModelSet, "Singer model was replaced"));
        }
        auto loaded = handle->load(kind);
        if (!loaded)
            return recordError(loaded.takeError());
        execution->model.inference = loaded.take();
        if (const auto *stage = handle->stages().find(kind))
            execution->model.importOptions = stage->options;
    }
    const auto *stage = execution->model.inference.get();
    std::unique_lock lock(g_executionMutex);
    if (g_claimedStages.contains(stage)) {
        m_waitingForStage = true;
        g_stageAvailable.wait(lock,
                              [&] { return m_stopRequested || !g_claimedStages.contains(stage); });
        m_waitingForStage = false;
    }
    if (m_stopRequested)
        return srt::core::Error(srt::core::ErrorCode::Aborted, "Inference canceled");
    g_claimedStages.insert(stage);
    execution->claimed = true;
    return Handle(*this, std::move(execution));
}

bool ActiveInference::waitingForStage() const {
    std::lock_guard lock(g_executionMutex);
    return m_waitingForStage;
}

void ActiveInference::stop() {
    // Pin the claim until stop returns, even if the worker finishes in the meantime.
    std::shared_ptr<Execution> execution;
    {
        std::lock_guard lock(g_executionMutex);
        if (std::exchange(m_stopRequested, true))
            return;
        execution = m_running.lock();
    }
    g_stageAvailable.notify_all();
    if (execution)
        execution->model.inference->stop();
}

auto createParamInfo(const std::string_view tag) -> Co::InputParameterInfo {
    if (tag == Co::Tags::Pitch.name()) {
        return Co::InputParameterInfo{Co::Tags::Pitch};
    } else if (tag == Co::Tags::Breathiness.name()) {
        return Co::InputParameterInfo{Co::Tags::Breathiness};
    } else if (tag == Co::Tags::Energy.name()) {
        return Co::InputParameterInfo{Co::Tags::Energy};
    } else if (tag == Co::Tags::Gender.name()) {
        return Co::InputParameterInfo{Co::Tags::Gender};
    } else if (tag == Co::Tags::Tension.name()) {
        return Co::InputParameterInfo{Co::Tags::Tension};
    } else if (tag == Co::Tags::Velocity.name()) {
        return Co::InputParameterInfo{Co::Tags::Velocity};
    } else if (tag == Co::Tags::Voicing.name()) {
        return Co::InputParameterInfo{Co::Tags::Voicing};
    } else if (tag == Co::Tags::MouthOpening.name()) {
        return Co::InputParameterInfo{Co::Tags::MouthOpening};
    } else if (tag == Co::Tags::ToneShift.name()) {
        return Co::InputParameterInfo{Co::Tags::ToneShift};
    } else if (tag == Co::Tags::F0.name()) {
        return Co::InputParameterInfo{Co::Tags::F0};
    } else if (tag == Co::Tags::Expr.name()) {
        return Co::InputParameterInfo{Co::Tags::Expr};
    }
    return Co::InputParameterInfo{};
}

auto convertInputWords(const QList<InferWord> &words, const std::string &speakerName,
                       const InferSpeakerMix &speakerMix,
                       const std::map<std::string, std::string> &speakerMapping, QString &error)
    -> std::vector<Co::InputWordInfo> {

    // Pre-convert speakerMix sources → static per-phone speaker weights.
    // Duration has no frame-level speakers field (DurationStartInput only has
    // words + duration), so phoneme-level Speaker is the only mix path.
    // For stages with frame-level speakers (Pitch/Variance/Acoustic), the
    // frame-level InputSpeakerInfo takes precedence; per-phone speakers here
    // are still filled for consistency but may be overridden.
    // Duration does not support time curves: take the first proportion as a
    // static weight (empty proportions → 1.0).
    std::vector<std::pair<std::string, double>> staticMix;
    if (speakerMix.sources.isEmpty()) {
        // Fallback to single speaker (backward compatible).
        std::string mapped;
        if (!mapSpeakerName(speakerName, speakerMapping, mapped)) {
            error = QCoreApplication::translate("InferTaskCommon",
                                                "Speaker mapping not found for speaker %1")
                        .arg(QString::fromStdString(speakerName));
            return {};
        }
        staticMix.emplace_back(std::move(mapped), 1.0);
    } else {
        for (const auto &source : std::as_const(speakerMix.sources)) {
            if (!source.isValid()) {
                error =
                    QCoreApplication::translate("InferTaskCommon", "Invalid speaker mix source");
                return {};
            }
            std::string mapped;
            const auto srcName = source.speaker.toStdString();
            if (!mapSpeakerName(srcName, speakerMapping, mapped)) {
                error = QCoreApplication::translate("InferTaskCommon",
                                                    "Speaker mapping not found for speaker %1")
                            .arg(source.speaker);
                return {};
            }
            const double p = source.proportions.isEmpty() ? 1.0 : source.proportions.first();
            staticMix.emplace_back(std::move(mapped), p);
        }
    }

    std::vector<Co::InputWordInfo> inputWords;
    inputWords.reserve(words.size());

    for (const auto &word : std::as_const(words)) {
        std::vector<Co::InputNoteInfo> inputNotes;
        inputNotes.reserve(word.notes.size());
        for (const auto &note : std::as_const(word.notes)) {
            inputNotes.emplace_back(
                Co::InputNoteInfo{/* key */ note.key,
                                  /* cents */ note.cents,
                                  /* duration */ note.duration,
                                  /* glide */ note.glide == "up" ? Co::GlideType::GT_Up
                                  : note.glide == "down"         ? Co::GlideType::GT_Down
                                                                 : Co::GlideType::GT_None,
                                  /* is_rest */ note.is_rest});
        }

        std::vector<Co::InputPhonemeInfo> inputPhones;
        inputPhones.reserve(word.phones.size());
        for (const auto &phone : std::as_const(word.phones)) {
            std::vector<Co::InputPhonemeInfo::Speaker> speakers;
            speakers.reserve(staticMix.size());
            for (const auto &[name, p] : staticMix) {
                speakers.emplace_back(Co::InputPhonemeInfo::Speaker{name, p});
            }
            inputPhones.emplace_back(
                Co::InputPhonemeInfo{/* token */ phone.token.toStdString(),
                                     /* language */ phone.languageDictId.toStdString(),
                                     /* tone */ phone.tone,
                                     /* start */ phone.start,
                                     /* speakers */ std::move(speakers)});
        }
        inputWords.emplace_back(Co::InputWordInfo{std::move(inputPhones), std::move(inputNotes)});
    }

    return inputWords;
}

auto convertInputParams(const QList<InferParam> &params) -> std::vector<Co::InputParameterInfo> {
    std::vector<Co::InputParameterInfo> inputParams;
    inputParams.reserve(params.size());
    for (const auto &param : std::as_const(params)) {
        auto inputParam = createParamInfo(param.tag.toStdString());
        if (inputParam.tag.name().empty()) {
            continue;
        }
        inputParam.interval = param.interval;
        inputParam.values = {param.values.begin(), param.values.end()};
        if (param.retake.end > param.retake.start) {
            inputParam.retake =
                Co::InputParameterInfo::RetakeRange{param.retake.start, param.retake.end};
        }
        inputParams.emplace_back(std::move(inputParam));
    }
    return inputParams;
}

auto createStaticSpeaker(const std::string &speaker) -> Co::InputSpeakerInfo {
    Co::InputSpeakerInfo inputSpeaker;
    inputSpeaker.name = std::move(speaker);
    inputSpeaker.proportions = {1.0};
    inputSpeaker.interval = 0;
    return inputSpeaker;
}

auto convertInputSpeakers(const InferSpeakerMix &speakerMix,
                          const std::map<std::string, std::string> &speakerMapping, QString &error)
    -> std::vector<Co::InputSpeakerInfo> {
    std::vector<Co::InputSpeakerInfo> inputSpeakers;
    inputSpeakers.reserve(speakerMix.sources.size());

    for (const auto &source : speakerMix.sources) {
        if (!source.isValid()) {
            error = QCoreApplication::translate("InferTaskCommon", "Invalid speaker mix source");
            return {};
        }

        std::string mappedSpeakerName;
        const auto speakerName = source.speaker.toStdString();
        if (!mapSpeakerName(speakerName, speakerMapping, mappedSpeakerName)) {
            error = QCoreApplication::translate("InferTaskCommon",
                                                "Speaker mapping not found for speaker %1")
                        .arg(source.speaker);
            return {};
        }

        Co::InputSpeakerInfo inputSpeaker;
        inputSpeaker.name = std::move(mappedSpeakerName);
        inputSpeaker.interval = source.interval;
        inputSpeaker.proportions.assign(source.proportions.begin(), source.proportions.end());
        inputSpeakers.emplace_back(std::move(inputSpeaker));
    }

    return inputSpeakers;
}
