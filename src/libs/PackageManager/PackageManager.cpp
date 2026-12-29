#include "PackageManager.h"

#include <lite/Support/StringUtils.h>
#include <lite/Support/VersionUtils.h>
#include <lite/PackageManager/Models/PackageInfo.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/PackageManager/Tasks/GetInstalledPackagesTask.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <thread>

#include <stdcorelib/path.h>
#include <stdcorelib/system.h>

#include <synthrt/Core/Support/DisplayText.h>
#include <synthrt/Core/Support/JSON.h>
#include <diffsinger/Bank/PackageManifest.h>
#include <diffsinger/Bank/SingerManifest.h>

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QLocale>
#include <QScopeGuard>
#include <QSet>

#if defined(Q_OS_MAC)
#  include <lite/Support/MacOSUtils.h>
#endif

namespace fs = std::filesystem;

namespace {
    const ds::bank::InferenceInfo *findInference(const ds::bank::PackageManifest &manifest,
                                                 const std::string &id,
                                                 const std::string &className) {
        for (const auto &inference : manifest.inferences()) {
            if (inference.id == id && inference.className == className)
                return &inference;
        }
        return nullptr;
    }

    /// Copies all translations of a synthrt DisplayText into a Qt map
    /// (language tag -> text, keys kept verbatim per ds-spec 2.4) so the host
    /// can re-resolve the display text per UI language without rescanning the
    /// voicebank.
    QMap<QString, QString> toLocalizedTextMap(const srt::core::DisplayText &text) {
        QMap<QString, QString> map;
        for (const auto &locale : text.locales()) {
            if (const auto *value = text.text(locale))
                map.insert(QString::fromStdString(locale), QString::fromStdString(*value));
        }
        return map;
    }

    QStringList toQStringList(const std::vector<std::string> &values) {
        QStringList result;
        result.reserve(static_cast<QStringList::size_type>(values.size()));
        for (const auto &value : values)
            result.append(QString::fromStdString(value));
        return result;
    }

    std::vector<const ds::bank::InferenceInfo *>
        stageCandidates(const ds::bank::PackageManifest &owningManifest,
                        const std::vector<ds::bank::PackageManifest> &manifests,
                        const std::string &id, const std::string &className) {
        if (const auto *inference = findInference(owningManifest, id, className))
            return {inference};

        std::vector<const ds::bank::InferenceInfo *> candidates;
        for (const auto &manifest : manifests) {
            if (const auto *inference = findInference(manifest, id, className))
                candidates.push_back(inference);
        }
        return candidates;
    }

    std::vector<const ds::bank::InferenceInfo *>
        reportedStageCandidates(const ds::bank::PackageManifest &owningManifest,
                                const std::vector<ds::bank::PackageManifest> &manifests,
                                const ds::bank::SingerCapabilityReport &report,
                                const std::string &className) {
        for (const auto &stage : report.stages) {
            if (stage.className == className)
                return stageCandidates(owningManifest, manifests, stage.stageId, className);
        }
        return {};
    }

    std::vector<const ds::bank::InferenceInfo *>
        importedStageCandidates(const ds::bank::PackageManifest &owningManifest,
                                const std::vector<ds::bank::PackageManifest> &manifests,
                                const ds::bank::SingerManifest &singer,
                                const std::string &className) {
        std::vector<const ds::bank::InferenceInfo *> candidates;
        for (const auto &stageImport : singer.imports()) {
            if (const auto *inference =
                    findInference(owningManifest, stageImport.inferenceId, className)) {
                candidates.push_back(inference);
            }
        }
        if (!candidates.empty())
            return candidates;

        for (const auto &stageImport : singer.imports()) {
            for (const auto &manifest : manifests) {
                if (const auto *inference =
                        findInference(manifest, stageImport.inferenceId, className)) {
                    candidates.push_back(inference);
                }
            }
        }
        return candidates;
    }

    std::optional<QStringList>
        acousticParameters(const ds::bank::PackageManifest &owningManifest,
                           const std::vector<ds::bank::PackageManifest> &manifests,
                           const ds::bank::SingerCapabilityReport &report) {
        const auto candidates =
            reportedStageCandidates(owningManifest, manifests, report, "ai.svs.AcousticInference");
        std::optional<QStringList> result;
        for (const auto *candidate : candidates) {
            const auto parameters = toQStringList(candidate->parameters);
            if (result && *result != parameters)
                return std::nullopt;
            result = parameters;
        }
        return result;
    }

    std::optional<bool> configurationFlag(const ds::bank::InferenceInfo &inference,
                                          const std::string &name, const bool defaultValue) {
        std::ifstream file(inference.configPath);
        if (!file.is_open())
            return std::nullopt;

        std::stringstream buffer;
        buffer << file.rdbuf();
        std::string parseError;
        const auto root = srt::core::JsonValue::fromJson(buffer.str(), true, &parseError);
        if (!parseError.empty() || !root.isObject())
            return std::nullopt;

        const auto &rootObject = root.toObject();
        const auto configurationIt = rootObject.find("configuration");
        if (configurationIt == rootObject.end() || !configurationIt->second.isObject())
            return std::nullopt;

        const auto &configuration = configurationIt->second.toObject();
        const auto valueIt = configuration.find(name);
        if (valueIt == configuration.end())
            return defaultValue;
        if (!valueIt->second.isBool())
            return std::nullopt;
        return valueIt->second.toBool();
    }

    std::optional<bool>
        consistentConfigurationFlag(const std::vector<const ds::bank::InferenceInfo *> &candidates,
                                    const std::string &name, const bool defaultValue) {
        std::optional<bool> result;
        for (const auto *candidate : candidates) {
            const auto value = configurationFlag(*candidate, name, defaultValue);
            if (!value || (result && *result != *value))
                return std::nullopt;
            result = value;
        }
        return result;
    }

    std::optional<bool> reportedStageFlag(const ds::bank::PackageManifest &owningManifest,
                                          const std::vector<ds::bank::PackageManifest> &manifests,
                                          const ds::bank::SingerCapabilityReport &report,
                                          const std::string &className, const std::string &name,
                                          const bool defaultValue) {
        return consistentConfigurationFlag(
            reportedStageCandidates(owningManifest, manifests, report, className), name,
            defaultValue);
    }

    std::optional<bool> importedStageFlag(const ds::bank::PackageManifest &owningManifest,
                                          const std::vector<ds::bank::PackageManifest> &manifests,
                                          const ds::bank::SingerManifest &singer,
                                          const std::string &className, const std::string &name,
                                          const bool defaultValue) {
        return consistentConfigurationFlag(
            importedStageCandidates(owningManifest, manifests, singer, className), name,
            defaultValue);
    }
}

struct PackageManager::RefreshRequest {
    QStringList paths;
    std::thread::id owner = std::this_thread::get_id();
    uint64_t generation = 0;
    bool rejected = false;
};

PackageManager::PackageManager(QObject *parent, std::function<bool()> waitForSession)
    : QObject(parent), m_waitForSession(std::move(waitForSession)) {
}

PackageManager::~PackageManager() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(PackageManager)

void PackageManager::publishStatus(ModuleStatus status) {
    {
        const std::lock_guard lock(m_refreshMutex);
        // A failed rescan leaves the last committed catalog available.
        if (m_catalogGeneration != 0)
            status = ModuleStatus::Ready;
        if (m_status == status)
            return;
        m_status = status;
    }
    QMetaObject::invokeMethod(this, [this, status] {
        {
            const std::lock_guard lock(m_refreshMutex);
            if (m_status != status)
                return;
        }
        Q_EMIT moduleStatusChanged(status);
    });
}

void PackageManager::initialize(const QStringList &searchPaths) {
    {
        const std::lock_guard lock(m_refreshMutex);
        if (m_initializing || m_catalogGeneration != 0)
            return;
        m_initializing = true;
    }
    publishStatus(ModuleStatus::Loading);
    auto *task = new GetInstalledPackagesTask(searchPaths);
    connect(
        task, &GetInstalledPackagesTask::finished, this,
        [this, task] {
            {
                const std::lock_guard lock(m_refreshMutex);
                m_initializing = false;
            }
            taskManager->removeTask(task);
            if (!task->result) {
                if (!task->terminated())
                    qWarning() << "Package scan failed:" << task->result.getError().message;
                publishStatus(ModuleStatus::Error);
            }
            delete task;
        },
        Qt::QueuedConnection);
    taskManager->addAndStartTask(task);
}

Expected<GetInstalledPackagesResult, GetInstalledPackagesError>
    PackageManager::refreshInstalledPackages(const QStringList &searchPathsQt,
                                             RefreshCommitGate commitGate) try {
    QStringList paths;
    for (const auto &entry : searchPathsQt) {
        const auto path = entry.isEmpty() ? entry : QDir(entry).absolutePath();
        if (!paths.contains(path))
            paths.append(path);
    }
    std::shared_ptr<RefreshRequest> request;
    const auto finish = qScopeGuard([this, &request] {
        if (!request)
            return;
        QList<PackageInfo> packages;
        {
            const std::lock_guard lock(m_refreshMutex);
            if (request->generation)
                packages = m_result.successfulPackages;
            m_refresh.reset();
        }
        m_refreshCompleted.notify_all();
        if (request->generation) {
            publishStatus(ModuleStatus::Ready);
            Q_EMIT packagesRefreshed(packages);
        } else if (!request->rejected) {
            publishStatus(ModuleStatus::Error);
        }
    });
    {
        std::unique_lock lock(m_refreshMutex);
        while (m_refresh) {
            const auto active = m_refresh;
            if (active->owner == std::this_thread::get_id()) {
                return GetInstalledPackagesError{GetInstalledPackagesErrorType::Unknown,
                                                 QStringLiteral("Recursive package refresh")};
            }
            m_refreshCompleted.wait(lock, [&] { return m_refresh != active; });
            // A waiter may wake after another scan has already replaced the catalog.
            if (active->generation && active->generation == m_catalogGeneration &&
                active->paths == paths) {
                const auto result = m_result;
                lock.unlock();
                if (commitGate && !commitGate())
                    return GetInstalledPackagesResult{};
                return result;
            }
        }
        request = std::make_shared<RefreshRequest>();
        request->paths = std::move(paths);
        m_refresh = request;
    }

    {
        QElapsedTimer timer;
        timer.start();
        GetInstalledPackagesResult result;

        std::vector<fs::path> searchPaths;
        for (const auto &pathQt : std::as_const(request->paths)) {
            const auto path = StringUtils::qstr_to_path(pathQt);
            std::error_code error;
            const bool exists = fs::exists(path, error);
            const bool isDirectory = exists && fs::is_directory(path, error);
            if (error || !isDirectory) {
                const auto message = error ? tr("Unable to access directory: %1")
                                                 .arg(QString::fromStdString(error.message()))
                                           : tr("Path is not a valid directory");
                result.failedPackages.emplace_back(pathQt, message);
                continue;
            }
            searchPaths.push_back(path);
        }
        if (searchPaths.empty() && !result.failedPackages.isEmpty()) {
            const auto &failure = result.failedPackages.constFirst();
            return GetInstalledPackagesError{GetInstalledPackagesErrorType::Unknown,
                                             failure.path + QStringLiteral(": ") + failure.reason};
        }

        // SynthrtEngine::initialize is triggered asynchronously by InferEngine
        // on a separate task. VoicebankSession (Stage 1: voicebank scan +
        // LanguageService metadata) must be ready before we can query the
        // snapshot. We wait on sessionReady() rather than initialized() so
        // PackageManager doesn't block on Stage 2 (ONNX model loading), which
        // is slow and not needed for package enumeration. Uses a condition
        // variable internally — no polling.
        auto &engine = SynthrtEngine::instance();
        if (!(m_waitForSession ? m_waitForSession() : engine.waitForSession())) {
            return GetInstalledPackagesError{
                GetInstalledPackagesErrorType::SessionTimeout,
                QStringLiteral("SynthrtEngine session initialization timed out"),
            };
        }
        if (!engine.sessionReady()) {
            return GetInstalledPackagesError{
                GetInstalledPackagesErrorType::MetadataBackendNotInitialized,
                QStringLiteral("SynthrtEngine session is unavailable"),
            };
        }
        // Session refresh publishes shared inference state, so admission must precede it.
        if (commitGate && !commitGate()) {
            request->rejected = true;
            return result;
        }
        auto refreshed = engine.refreshVoicebanks(searchPaths);
        if (!refreshed) {
            return GetInstalledPackagesError{
                GetInstalledPackagesErrorType::Unknown,
                QString::fromUtf8(refreshed.error().message()),
            };
        }
        const auto snapshot = refreshed->snapshot;
        for (const auto &diagnostic : refreshed->diagnostics) {
            if (diagnostic.severity != srt::core::Severity::Error)
                continue;
            // The backend may include the source path only in its diagnostic message.
            result.failedPackages.emplace_back(QString{},
                                               QString::fromStdString(diagnostic.message));
        }

        // Iterate packages (valid + invalid). For valid packages, look up the
        // manifest via VoicebankSnapshot::findManifest(). Singers are looked up
        // by matching singer.ref.packageId + singer.ref.version to the package.
        for (const auto &status : snapshot->packages) {
            if (!status.valid) {
                result.failedPackages.emplace_back(StringUtils::path_to_qstr(status.rootPath),
                                                   QString::fromStdString(status.error.message));
                continue;
            }

            const auto packageId = QString::fromStdString(status.packageId);
            const auto packageVersion = VersionUtils::stdc_to_qt(status.version);

            const auto *manifest = snapshot->findManifest(status.packageId, status.version);
            if (!manifest) {
                result.failedPackages.emplace_back(
                    StringUtils::path_to_qstr(status.rootPath),
                    QStringLiteral("Manifest not available for package %1").arg(packageId));
                continue;
            }

            const auto vendorText = manifest->author();
            const auto descriptionText = manifest->description();
            const auto licenseText = manifest->license();
            PackageInfo packageInfo(packageId, packageVersion,
                                    QString::fromStdString(vendorText.text()),
                                    QString::fromStdString(descriptionText.text()),
                                    QString::fromStdString(licenseText.text()), {}, {},
                                    StringUtils::path_to_qstr(status.rootPath));
            packageInfo.setLocalizedVendor(toLocalizedTextMap(vendorText));
            packageInfo.setLocalizedDescription(toLocalizedTextMap(descriptionText));
            packageInfo.setLocalizedLicense(toLocalizedTextMap(licenseText));

            // Find singers belonging to this package version.
            for (const auto &singerSnapshot : snapshot->singers) {
                if (singerSnapshot.ref.packageId != status.packageId ||
                    singerSnapshot.ref.version != status.version.toString()) {
                    continue;
                }

                QList<LanguageInfo> languageInfos;
                QList<SpeakerInfo> speakerInfos;
                const ds::bank::SingerManifest *singerManifest = nullptr;
                for (const auto &singer : manifest->singers()) {
                    if (singer.singerId() != singerSnapshot.ref.singerId) {
                        continue;
                    }
                    singerManifest = &singer;
                    for (const auto &lang : singer.languages()) {
                        LanguageInfo langInfo(QString::fromStdString(lang.languageId()),
                                              QString::fromStdString(lang.name().text()),
                                              QString::fromStdString(lang.g2pId()),
                                              StringUtils::path_to_qstr(lang.dict()),
                                              QString::fromStdString(lang.s2pMode()),
                                              QString::fromStdString(lang.onsetMode()),
                                              StringUtils::path_to_qstr(lang.s2pFile()),
                                              StringUtils::path_to_qstr(lang.onsetFile()));
                        if (lang.hasG2pPackageVersion()) {
                            langInfo.setG2pPackageVersion(
                                QString::fromStdString(lang.g2pPackageVersion().toString()));
                        }
                        QStringList g2pPaths;
                        g2pPaths.reserve(
                            static_cast<QStringList::size_type>(lang.g2pPackages().size()));
                        for (const auto &p : lang.g2pPackages()) {
                            g2pPaths << StringUtils::path_to_qstr(p);
                        }
                        langInfo.setG2pPackagePaths(g2pPaths);
                        langInfo.setLocalizedNames(toLocalizedTextMap(lang.name()));
                        languageInfos.append(std::move(langInfo));
                    }
                    for (const auto &spk : singer.speakers()) {
                        SpeakerInfo liteSpk(QString::fromStdString(spk.speakerId()),
                                            QString::fromStdString(spk.name().text()));
                        // B-13 lite 侧: toneRange 映射 + 兼容旧 toneMin/toneMax QString
                        liteSpk.setLocalizedNames(toLocalizedTextMap(spk.name()));
                        if (spk.toneRange()) {
                            const auto lo = spk.toneRange()->first;
                            const auto hi = spk.toneRange()->second;
                            liteSpk.setToneRange(std::make_pair(lo, hi));
                            // Legacy tone range fields are serialized protocol values.
                            liteSpk.setToneMin(QString::number(lo));
                            liteSpk.setToneMax(QString::number(hi));
                        }
                        speakerInfos.emplace_back(std::move(liteSpk));
                    }
                    break;
                }

                if (languageInfos.isEmpty()) {
                    for (const auto &langInfo : singerSnapshot.languageInfos) {
                        const auto id = QString::fromStdString(langInfo.languageId());
                        languageInfos.emplace_back(id, id);
                    }
                }
                if (speakerInfos.isEmpty()) {
                    for (const auto &spkInfo : singerSnapshot.speakerInfos) {
                        const auto id = QString::fromStdString(spkInfo.speakerId());
                        speakerInfos.emplace_back(id, id);
                    }
                }

                // 从 snapshot.capabilityReport 提取 lite 侧 capability 摘要
                // 并标记每个 liteSpk.mixable（mixableSpeakers 集合成员）。
                // 纯 G2P 包或 Inconsistent 声库 capabilityReport 为 nullopt / mixableSpeakers 空，
                // lite UI 据此展示降级信息。
                std::optional<SingerCapabilitySummary> capSummary;
                if (singerSnapshot.capabilityReport) {
                    const auto &report = *singerSnapshot.capabilityReport;
                    SingerCapabilitySummary summary;
                    for (const auto &spk : report.mixableSpeakers)
                        summary.mixableSpeakers.append(QString::fromStdString(spk));
                    summary.speakerConsistency = static_cast<int>(report.speakerConsistency);
                    for (const auto &w : report.speakerWarnings)
                        summary.speakerWarnings.append(QString::fromStdString(w));
                    summary.acousticParameters =
                        acousticParameters(*manifest, snapshot->manifests, report);
                    summary.pitchUsesExpressiveness =
                        reportedStageFlag(*manifest, snapshot->manifests, report,
                                          "ai.svs.PitchInference", "useExpressiveness", true);
                    if (singerManifest) {
                        summary.vocoderPitchControllable = importedStageFlag(
                            *manifest, snapshot->manifests, *singerManifest,
                            "ai.svs.VocoderInference", "pitchControllable", false);
                    }

                    for (const auto &ph : report.effectivePhonemes)
                        summary.effectivePhonemes.append(QString::fromStdString(ph));
                    summary.phonemeConsistency = static_cast<int>(report.phonemeConsistency);
                    for (const auto &w : report.phonemeWarnings)
                        summary.phonemeWarnings.append(QString::fromStdString(w));
                    summary.phonemeDegraded = report.phonemeDegraded;

                    for (const auto &lang : report.effectiveLanguages)
                        summary.effectiveLanguages.append(QString::fromStdString(lang));
                    summary.languageConsistency = static_cast<int>(report.languageConsistency);
                    for (const auto &w : report.languageWarnings)
                        summary.languageWarnings.append(QString::fromStdString(w));
                    capSummary = std::move(summary);

                    // 标记每个 liteSpk.mixable（singer 域名匹配）
                    QSet<QString> mixableSet;
                    for (const auto &spk : report.mixableSpeakers)
                        mixableSet.insert(QString::fromStdString(spk));
                    for (auto &liteSpk : speakerInfos)
                        liteSpk.setMixable(mixableSet.contains(liteSpk.id()));
                }

                SingerInfo singerInfo(
                    SingerIdentifier{QString::fromStdString(singerSnapshot.ref.singerId), packageId,
                                     packageVersion},
                    QString::fromStdString(singerSnapshot.name.text()), std::move(speakerInfos),
                    std::move(languageInfos),
                    QString::fromStdString(singerSnapshot.defaultLanguage));
                // Project the routes the language service can actually resolve
                // for this singer, so a declared language without a route is not
                // offered as convertible. Without ready metadata the projection
                // stays absent and consumers fall back to the declared list.
                if (engine.languageService().metadataReady()) {
                    QStringList conversionLanguages;
                    for (const auto &languageInfo : singerInfo.languages()) {
                        auto route =
                            engine.resolveLanguageRoute(singerInfo.identifier(), languageInfo.id());
                        if (route)
                            conversionLanguages.append(languageInfo.id());
                    }
                    singerInfo.setConversionLanguages(conversionLanguages);
                }
                singerInfo.setLocalizedNames(toLocalizedTextMap(singerSnapshot.name));
                singerInfo.setCapability(std::move(capSummary));
                switch (singerSnapshot.resolutionState) {
                    case ds::bank::ResolutionState::Resolved:
                        singerInfo.setResolutionState(ResolutionState::Resolved);
                        break;
                    case ds::bank::ResolutionState::Missing:
                        singerInfo.setResolutionState(ResolutionState::Missing);
                        break;
                    case ds::bank::ResolutionState::Pending:
                    default:
                        singerInfo.setResolutionState(ResolutionState::Pending);
                        break;
                }
                packageInfo.addSinger(singerInfo);
            }
            result.successfulPackages.append(std::move(packageInfo));
        }

        qDebug() << "Package scan completed in" << timer.elapsed() << "ms";
        QHash<SingerIdentifier, PackageInfo> packages;
        QHash<SingerIdentifier, SingerInfo> singers;
        for (const auto &packageInfo : std::as_const(result.successfulPackages)) {
            for (const auto &singerInfo : packageInfo.singers()) {
                packages.insert(singerInfo.identifier(), packageInfo);
                singers.insert(singerInfo.identifier(), singerInfo);
            }
        }
        {
            const std::lock_guard lock(m_refreshMutex);
            m_result = result;
            m_packageLocator.swap(packages);
            m_singerLocator.swap(singers);
            request->generation = ++m_catalogGeneration;
        }
        return result;
    }
} catch (const std::exception &error) {

    return GetInstalledPackagesError{GetInstalledPackagesErrorType::Unknown,
                                     QString::fromUtf8(error.what())};
} catch (...) {
    return GetInstalledPackagesError{GetInstalledPackagesErrorType::Unknown,
                                     QStringLiteral("Package refresh failed")};
}

GetInstalledPackagesResult PackageManager::installedPackages() const {
    const std::lock_guard lock(m_refreshMutex);
    return m_result;
}

PackageInfo PackageManager::findPackageByIdentifier(const SingerIdentifier &identifier) const {
    const std::lock_guard lock(m_refreshMutex);
    const auto it = m_packageLocator.constFind(identifier);
    if (it == m_packageLocator.constEnd()) {
        return {};
    }
    return it.value();
}

SingerInfo PackageManager::findSingerByIdentifier(const SingerIdentifier &identifier) const {
    const std::lock_guard lock(m_refreshMutex);
    const auto it = m_singerLocator.constFind(identifier);
    if (it == m_singerLocator.constEnd()) {
        return {};
    }
    return it.value();
}

QString PackageManager::srtErrorToString(const srt::core::Error &error) {
    // v4: use ErrorCode system (error.codeString() returns e.g.
    // "Package::ManifestInvalid", "Inference::ModelLoadFailed") instead of
    // the deprecated Error::Type enum which only had 10 generic values and
    // lost all Package/Inference/G2P/Driver/S2P/SVS categorization.
    const QString code = QString::fromLatin1(error.codeString());
    const QString message = QString::fromStdString(error.message());
    if (error.ok()) {
        return tr("No error: ") + message;
    }
    return QStringLiteral("[%1] %2").arg(code, message);
}
