#ifndef INFERTASKCOMMON_H
#define INFERTASKCOMMON_H

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <QList>
#include <QString>

#include <diffsinger/Infer/dsinfer/Api/Inferences/Common/1/CommonApiL1.h>
#include <diffsinger/Infer/dsinfer/Api/Inferences/Acoustic/1/AcousticApiL1.h>

#include <diffsinger/Session/ModelSetHandle.h>

class InferWord;
class InferParam;
struct InferSpeakerMix;

class ActiveInference final {
    struct Execution;

public:
    ActiveInference() = default;
    ActiveInference(const ActiveInference &) = delete;
    ActiveInference &operator=(const ActiveInference &) = delete;

    struct Model {
        srt::core::NO<srt::svs::Inference> inference;
        srt::core::NO<srt::svs::InferenceImportOptions> importOptions;
    };

    class Handle final {
    public:
        Handle(const Handle &) = delete;
        Handle &operator=(const Handle &) = delete;
        Handle(Handle &&other) noexcept = default;
        Handle &operator=(Handle &&) = delete;

        [[nodiscard]] const Model &model() const noexcept;
        srt::core::Expected<srt::core::NO<srt::core::TaskResult>>
            start(const srt::core::NO<srt::core::TaskStartInput> &input);

    private:
        friend class ActiveInference;
        Handle(ActiveInference &owner, std::shared_ptr<Execution> execution);
        ActiveInference &m_owner;
        std::shared_ptr<Execution> m_execution;
    };

    // The returned handle owns this stage until the caller finishes reading its result.
    srt::core::Expected<Handle> acquire(const std::shared_ptr<ds::session::ModelSetHandle> &handle,
                                        ds::infer::StageKind kind);
    [[nodiscard]] bool waitingForStage() const;

    [[nodiscard]] bool sessionReplaced() const noexcept {
        return m_sessionReplaced.load(std::memory_order_acquire);
    }
    void stop();

private:
    srt::core::Error recordError(srt::core::Error error);
    std::weak_ptr<Execution> m_running;
    std::atomic<bool> m_sessionReplaced{false};
    bool m_waitingForStage = false;
    bool m_stopRequested = false;
};

auto createParamInfo(std::string_view tag) -> srt::svs::Api::Common::L1::InputParameterInfo;

auto convertInputWords(const QList<InferWord> &words, const std::string &speakerName,
                       const InferSpeakerMix &speakerMix,
                       const std::map<std::string, std::string> &speakerMapping, QString &error)
    -> std::vector<srt::svs::Api::Common::L1::InputWordInfo>;

// Serializes DirectML driver-facing inference and session lifecycle operations.
// Construct it before ModelSetHandle/Inference references so their destruction
// also completes before the guard unlocks. It is a no-op for other providers.
class InferDirectMLSerializationGuard final {
public:
    InferDirectMLSerializationGuard();
    ~InferDirectMLSerializationGuard();

    InferDirectMLSerializationGuard(const InferDirectMLSerializationGuard &) = delete;
    InferDirectMLSerializationGuard &operator=(const InferDirectMLSerializationGuard &) = delete;

private:
    bool m_locked = false;
};

auto convertInputParams(const QList<InferParam> &params)
    -> std::vector<srt::svs::Api::Common::L1::InputParameterInfo>;

auto createStaticSpeaker(const std::string &speaker) -> srt::svs::Api::Common::L1::InputSpeakerInfo;

auto convertInputSpeakers(const InferSpeakerMix &speakerMix,
                          const std::map<std::string, std::string> &speakerMapping, QString &error)
    -> std::vector<srt::svs::Api::Common::L1::InputSpeakerInfo>;

#endif // INFERTASKCOMMON_H
