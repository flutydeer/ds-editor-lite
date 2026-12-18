#include "SingerPipeline.h"

#include <memory>
#include <mutex>
#include <utility>

#include <synthrt/Core/ContribSpecExtension.h>

#include <dsinfer/Api/Singers/DiffSinger/1/DiffSingerApiL1.h>

namespace lite::synthrt {

    namespace Ds = ds::Api::DiffSinger::L1;

    class SingerPipeline::Impl {
    public:
        Impl(srt::PackageHandle package, srt::SingerSpec &singer,
             std::unique_ptr<srt::SingerPipelineExecutive> pipeline)
            : package(std::move(package)), singer(&singer), pipeline(std::move(pipeline)) {
        }

        /// Keep the package alive until all borrowed declarations and executives are destroyed.
        srt::PackageHandle package;

        /// Borrowed declaration, kept alive by package.
        srt::SingerSpec *singer;

        /// Cache absent stages, but retry model initialization failures after files are repaired.
        template <class Executive, class Options, class InitArgs, class Make>
        srt::Expected<Executive *> stage(Executive *&slot, bool &tried, std::string &why,
                                         Make make) {
            std::lock_guard guard(mutex);
            if (slot != nullptr) {
                return slot;
            }
            if (tried) {
                return srt::Error(srt::Error::FeatureNotSupported, why);
            }
            tried = true;
            Options options;
            auto created = make(options);
            if (!created) {
                why = created.error().toString();
                return created.takeError();
            }
            auto executive = std::unique_ptr<Executive>(created.take());
            if (auto started = executive->initialize(InitArgs{}); !started) {
                why = started.error().toString();
                // Do not cache initialization failures; explicit retries may follow a model repair.
                tried = false;
                return started.takeError();
            }
            slot = executive.release();
            return slot;
        }

        std::mutex mutex;
        std::unique_ptr<srt::SingerPipelineExecutive> pipeline;

        /// Returns the pipeline as the DiffSinger contract that create() established.
        ///
        /// This converts with a static cast instead of the as<> helper. That helper asserts the
        /// dynamic type through RTTI, which cannot match across modules here: the provider builds
        /// the executive in its own binary, and the DiffSinger API interface classes carry no
        /// export attribute while synthrt builds with hidden visibility, so the provider's type
        /// information and ours are distinct on macOS. The contract is already known because
        /// create() resolves the extension by the DiffSinger pipeline contract.
        Ds::PipelineExecutive *typedPipeline() const {
            return static_cast<Ds::PipelineExecutive *>(pipeline.get());
        }

        ds::Api::Duration::L1::Executive *durationStage = nullptr;
        ds::Api::Pitch::L1::Executive *pitchStage = nullptr;
        ds::Api::Variance::L1::Executive *varianceStage = nullptr;
        ds::Api::Acoustic::L1::Executive *acousticStage = nullptr;
        ds::Api::Vocoder::L1::Executive *vocoderStage = nullptr;

        bool durationTried = false;
        bool pitchTried = false;
        bool varianceTried = false;
        bool acousticTried = false;
        bool vocoderTried = false;

        std::string durationWhy;
        std::string pitchWhy;
        std::string varianceWhy;
        std::string acousticWhy;
        std::string vocoderWhy;
    };

    srt::Expected<std::unique_ptr<SingerPipeline>>
        SingerPipeline::create(srt::PackageHandle package, srt::SingerSpec &singer) {
        auto *extension =
            srt::ContribSpecExtension::findFromSpec<Ds::PipelineExecutive>(singer);
        if (extension == nullptr) {
            // A missing pipeline extension means the singer contract is unsupported.
            return srt::Error(srt::Error::FeatureNotSupported,
                              "no installed provider implements the contract of this singer");
        }

        Ds::PipelineRuntimeOptions options;
        auto created = extension->as<srt::SingerPipelineExtension>()->createPipeline(options);
        if (!created) {
            return created.takeError().withContext("cannot build this singer's pipeline");
        }
        return std::unique_ptr<SingerPipeline>(
            new SingerPipeline(std::move(package), singer, created.take()));
    }

    SingerPipeline::SingerPipeline(srt::PackageHandle package, srt::SingerSpec &singer,
                                   std::unique_ptr<srt::SingerPipelineExecutive> pipeline)
        : _impl(std::make_unique<Impl>(std::move(package), singer, std::move(pipeline))) {
    }

    const srt::ContribImportOptions *SingerPipeline::options(SingerStage stage) const {
        const auto import = _impl->singer->findImport(roleOf(stage));
        return import ? import->options() : nullptr;
    }

    SingerPipeline::~SingerPipeline() = default;

    srt::Expected<ds::Api::Duration::L1::Executive *> SingerPipeline::duration() {
        auto *typed = _impl->typedPipeline();
        return _impl->stage<ds::Api::Duration::L1::Executive,
                            ds::Api::Duration::L1::RuntimeOptions,
                            ds::Api::Duration::L1::InitArgs>(
            _impl->durationStage, _impl->durationTried, _impl->durationWhy,
            [typed](const auto &options) { return typed->createDuration(options); });
    }

    srt::Expected<ds::Api::Pitch::L1::Executive *> SingerPipeline::pitch() {
        auto *typed = _impl->typedPipeline();
        return _impl->stage<ds::Api::Pitch::L1::Executive,
                            ds::Api::Pitch::L1::RuntimeOptions,
                            ds::Api::Pitch::L1::InitArgs>(
            _impl->pitchStage, _impl->pitchTried, _impl->pitchWhy,
            [typed](const auto &options) { return typed->createPitch(options); });
    }

    srt::Expected<ds::Api::Variance::L1::Executive *> SingerPipeline::variance() {
        auto *typed = _impl->typedPipeline();
        return _impl->stage<ds::Api::Variance::L1::Executive,
                            ds::Api::Variance::L1::RuntimeOptions,
                            ds::Api::Variance::L1::InitArgs>(
            _impl->varianceStage, _impl->varianceTried, _impl->varianceWhy,
            [typed](const auto &options) { return typed->createVariance(options); });
    }

    srt::Expected<ds::Api::Acoustic::L1::Executive *> SingerPipeline::acoustic() {
        auto *typed = _impl->typedPipeline();
        return _impl->stage<ds::Api::Acoustic::L1::Executive,
                            ds::Api::Acoustic::L1::RuntimeOptions,
                            ds::Api::Acoustic::L1::InitArgs>(
            _impl->acousticStage, _impl->acousticTried, _impl->acousticWhy,
            [typed](const auto &options) { return typed->createAcoustic(options); });
    }

    srt::Expected<ds::Api::Vocoder::L1::Executive *> SingerPipeline::vocoder() {
        auto *typed = _impl->typedPipeline();
        return _impl->stage<ds::Api::Vocoder::L1::Executive,
                            ds::Api::Vocoder::L1::RuntimeOptions,
                            ds::Api::Vocoder::L1::InitArgs>(
            _impl->vocoderStage, _impl->vocoderTried, _impl->vocoderWhy,
            [typed](const auto &options) { return typed->createVocoder(options); });
    }

}
