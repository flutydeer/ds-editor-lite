#include "InferencePage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "Modules/Inference/Utils/DmlGpuUtils.h"
#include "Modules/Inference/Utils/CudaGpuUtils.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <lite/GUI/Controls/Toast.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <qtconcurrentrun.h>
#include <QMCore/qmsystem.h>
#include <algorithm>
#include <utility>

InferencePage::InferencePage(AppOptionsDialog *host, GpuDetector detector)
    : OptionPageModel(host, AppOptionsGlobal::Inference), m_gpuDetector(std::move(detector)),
      m_gpuWatcher(this), m_scanWatcher(this) {
    if (!m_gpuDetector) {
        m_gpuDetector = [](const QString &provider) {
            if (provider == QStringLiteral("DirectML"))
                return DmlGpuUtils::getGpuList();
            if (provider == QStringLiteral("CUDA"))
                return CudaGpuUtils::getGpuList();
            return QList<GpuInfo>{};
        };
    }
    connect(&m_gpuWatcher, &QFutureWatcherBase::finished, this, [this] {
        const auto detected = std::exchange(m_activeProvider, {});
        if (detected == m_requestedProvider)
            applyGpuList(m_gpuWatcher.result());
        if (m_requestedProvider != detected && m_requestedProvider != QStringLiteral("CPU"))
            startGpuDetection(m_requestedProvider);
    });
    connect(&m_scanWatcher, &QFutureWatcherBase::finished, this, [this] {
        m_cache = m_scanWatcher.result();
        m_scanState = ScanState::Ready;
        emit valuesChanged();
    });
    connect(this, &OptionPageModel::valuesChanged, this, &InferencePage::requestGpuDetection);
    requestGpuDetection();
    startCacheScan();
}

OptionValues InferencePage::values() const {
    const auto *settings = appOptions->inference();
    const bool needsDevice = settings->executionProvider != QStringLiteral("CPU");
    const auto hint =
        needsDevice && !m_detecting && m_devices.isEmpty()
            ? tr("No available GPU found")
            : tr("GPUs with less than %L1 GiB VRAM are hidden")
                  .arg(static_cast<double>(kMinGpuVramBytes) / (1024 * 1024 * 1024), 0, 'f', 0);
    return {
        {Key::Provider, settings->executionProvider},
        {Key::Gpu, settings->selectedGpuId},
        {Key::GpuVisible, needsDevice},
        {Key::GpuEnabled, needsDevice && !m_devices.isEmpty() && !m_detecting},
        {Key::GpuHelp, hint},
        {Key::Sampling, settings->samplingSteps},
        {Key::Depth, settings->depth},
        {Key::Vocoder, settings->runVocoderOnCpu},
        {Key::Automatic, settings->autoStartInfer},
        {Key::Lookahead, settings->playbackLookaheadSeconds},
        {Key::Smooth, settings->pitch_smooth_kernel_size},
        {Key::Capacity, settings->singerSessionCacheCapacity},
        {Key::Timeout, settings->singerSessionIdleTimeoutSeconds},
        {Key::CacheText, cacheDescription()},
        {Key::CanScan, m_scanState == ScanState::Ready},
        {Key::CanClean, m_scanState == ScanState::Ready && !m_cache.files.isEmpty()}
    };
}

OptionValues InferencePage::choices() const {
    QVariantList providers;
    for (const auto provider :
         {ExecutionProvider::Cpu, ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        if (ExecutionProviderUtils::availableInBuild(provider)) {
            const auto name = ExecutionProviderUtils::toString(provider);
            providers.append(choice(name, name));
        }
    }
    QVariantList devices;
    if (m_detecting || m_devices.isEmpty()) {
        devices.append(
            choice(m_detecting ? tr("Detecting...") : tr("No available GPU found"), QString()));
    } else {
        devices.append(choice(tr("Default"), QString()));
        for (const auto &device : m_devices) {
            const auto label =
                QStringLiteral("%1 (%L2 GiB)")
                    .arg(device.description)
                    .arg(static_cast<double>(device.memory) / (1024 * 1024 * 1024), 0, 'f', 2);
            devices.append(choice(label, device.deviceId));
        }
    }
    QVariantList sampling;
    for (const int value : {1, 5, 10, 20, 50, 100})
        sampling.append(choice(QLocale().toString(value), value));
    QVariantList capacities;
    for (int value = InferenceOption::kSingerSessionCacheCapacityMin;
         value <= InferenceOption::kSingerSessionCacheCapacityMax; ++value)
        capacities.append(choice(QLocale().toString(value), value));
    capacities.append(
        choice(tr("Unlimited"), InferenceOption::kSingerSessionCacheCapacityUnlimited));
    QVariantList timeouts;
    for (int value = InferenceOption::kSingerSessionIdleTimeoutMinSeconds;
         value <= InferenceOption::kSingerSessionIdleTimeoutMaxSeconds;
         value += InferenceOption::kSingerSessionIdleTimeoutStepSeconds)
        timeouts.append(choice(tr("%L1 seconds").arg(value), value));
    timeouts.append(
        choice(tr("Unlimited"), InferenceOption::kSingerSessionIdleTimeoutUnlimitedSeconds));
    return {
        {Key::Provider, providers},
        {Key::Gpu, devices},
        {Key::Sampling, sampling},
        {Key::Capacity, capacities},
        {Key::Timeout, timeouts}
    };
}

void InferencePage::requestGpuDetection() {
    const auto provider = appOptions->inference()->executionProvider;
    if (provider == m_requestedProvider)
        return;
    m_requestedProvider = provider;
    m_devices.clear();
    m_detecting = provider != QStringLiteral("CPU");
    if (m_detecting && m_activeProvider.isEmpty())
        startGpuDetection(provider);
    emit labelsChanged();
    emit valuesChanged();
}

void InferencePage::startGpuDetection(const QString &provider) {
    m_activeProvider = provider;
    m_gpuWatcher.setFuture(QtConcurrent::run(m_gpuDetector, provider));
}

void InferencePage::applyGpuList(QList<GpuInfo> devices) {
    devices.removeIf([](const GpuInfo &gpu) { return gpu.memory < kMinGpuVramBytes; });
    m_devices = std::move(devices);
    m_detecting = false;
    emit labelsChanged();
    emit valuesChanged();
    if (m_devices.isEmpty() && save(Key::Provider, QStringLiteral("CPU"), false))
        Toast::show(
            tr("No available GPU found. The execution provider has been switched back to CPU."));
}

bool InferencePage::commit(Setting::Key key, const QVariant &value) {
    return save(key, value, true);
}

bool InferencePage::save(Setting::Key key, const QVariant &value, bool prompt) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return fail(snapshot.getError().message);
    auto settings = snapshot.get().inference;
    if (key == Key::Provider)
        settings.executionProvider = value.toString();
    else if (key == Key::Gpu) {
        if (m_detecting || m_devices.isEmpty())
            return false;
        const auto id = value.toString();
        const auto found = std::ranges::find(m_devices, id, &GpuInfo::deviceId);
        if (!id.isEmpty() && found == m_devices.cend())
            return false;
        settings.selectedGpuId = id;
        settings.selectedGpuIndex = id.isEmpty() ? -1 : found->index;
    } else if (key == Key::Sampling) {
        bool ok = false;
        const int steps = QLocale().toInt(value.toString(), &ok);
        if (!ok || steps < 1 || steps > 1000)
            return false;
        settings.samplingSteps = steps;
    } else if (key == Key::Depth)
        settings.depth = value.toDouble();
    else if (key == Key::Vocoder)
        settings.runVocoderOnCpu = value.toBool();
    else if (key == Key::Automatic)
        settings.autoStartInference = value.toBool();
    else if (key == Key::Lookahead)
        settings.playbackLookaheadSeconds = value.toInt();
    else if (key == Key::Smooth)
        settings.pitchSmoothKernelSize = value.toInt();
    else if (key == Key::Capacity)
        settings.singerSessionCacheCapacity = value.toInt();
    else if (key == Key::Timeout)
        settings.singerSessionIdleTimeoutSeconds = value.toInt();
    else
        return false;
    const auto result = runtime->settings().updateInference({}, settings);
    if (!result)
        return fail(result.getError().message);
    emit valuesChanged();
    if (prompt && (settings.executionProvider != snapshot.get().inference.executionProvider ||
                   settings.runVocoderOnCpu != snapshot.get().inference.runVocoderOnCpu)) {
        RestartDialog::showPrompt(tr("The settings will take effect after restarting the "
                                     "app. Do you want to restart now?"), m_host);
    }
    return true;
}

QString InferencePage::cacheDescription() const {
    if (m_scanState == ScanState::Scanning)
        return tr("Scanning...");
    if (m_scanState == ScanState::Cleaning)
        return tr("Cleaning...");
    if (m_cache.files.isEmpty())
        return tr("No cache files");
    return tr("%L1 files, %2")
        .arg(m_cache.files.size())
        .arg(QLocale().formattedDataSize(m_cache.totalBytes));
}

void InferencePage::startCacheScan() {
    if (m_scanState == ScanState::Scanning)
        return;
    m_scanState = ScanState::Scanning;
    emit valuesChanged();
    m_scanWatcher.setFuture(
        QtConcurrent::run(InferCacheUtils::scanCache, appOptions->inference()->cacheDirectory));
}

void InferencePage::trigger(Setting::Key key) {
    if (key == Key::CacheFolder)
        QM::reveal(appOptions->inference()->cacheDirectory);
    else if (key == Key::CacheScan && m_scanState == ScanState::Ready)
        startCacheScan();
    else if (key == Key::CacheClean && m_scanState == ScanState::Ready &&
             !m_cache.files.isEmpty())
        confirmCleanCache();
}

void InferencePage::confirmCleanCache() {
    const auto active = InferCacheUtils::collectActiveCacheFiles();
    const auto cacheDir = appOptions->inference()->cacheDirectory;
    const auto unused = std::ranges::count_if(m_cache.files, [&](const auto &info) {
        return !active.contains(
            QFileInfo(QDir(cacheDir).filePath(info.fileName)).absoluteFilePath().toLower());
    });
    MessageDialog dialog(tr("Clean Up Cache"),
                         tr("This will delete %L1 cache file(s) not used by open projects. Files "
                            "used by undo history and current playback will be kept.")
                             .arg(unused),
                         m_host);
    dialog.addButton(tr("Cancel"), 0, QPlatformDialogHelper::RejectRole);
    dialog.addAccentButton(tr("Clean Up"), 1, QPlatformDialogHelper::AcceptRole);
    if (dialog.exec() != 1)
        return;
    m_scanState = ScanState::Cleaning;
    emit valuesChanged();
    auto *watcher = new QFutureWatcher<InferCacheUtils::CleanResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto result = watcher->result();
        watcher->deleteLater();
        Toast::show(tr("Cache cleaned: %1 files, %2 released")
                        .arg(result.deletedCount)
                        .arg(QLocale().formattedDataSize(result.deletedBytes)));
        startCacheScan();
    });
    watcher->setFuture(QtConcurrent::run(InferCacheUtils::cleanCache, cacheDir, active));
}
