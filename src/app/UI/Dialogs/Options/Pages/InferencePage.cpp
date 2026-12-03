#include "InferencePage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "Modules/Inference/Utils/DmlGpuUtils.h"
#include "Modules/Inference/Utils/CudaGpuUtils.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include <lite/GUI/Controls/Toast.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <qtconcurrentrun.h>
#include <QMCore/qmsystem.h>
#include <algorithm>
#include <utility>

InferencePage::InferencePage(QWidget *host, GpuDetector detector)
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

QVariantMap InferencePage::values() const {
    const auto *settings = appOptions->inference();
    const bool needsDevice = settings->executionProvider != QStringLiteral("CPU");
    const auto hint =
        needsDevice && !m_detecting && m_devices.isEmpty()
            ? tr("No available GPU found")
            : tr("GPUs with less than %L1 GiB VRAM are hidden")
                  .arg(static_cast<double>(kMinGpuVramBytes) / (1024 * 1024 * 1024), 0, 'f', 0);
    return {
        {"provider",   settings->executionProvider                                },
        {"gpu",        settings->selectedGpuId                                    },
        {"gpuVisible", needsDevice                                                },
        {"gpuEnabled", needsDevice && !m_devices.isEmpty() && !m_detecting        },
        {"gpuHelp",    hint                                                       },
        {"sampling",   settings->samplingSteps                                    },
        {"depth",      settings->depth                                            },
        {"vocoder",    settings->runVocoderOnCpu                                  },
        {"automatic",  settings->autoStartInfer                                   },
        {"lookahead",  settings->playbackLookaheadSeconds                         },
        {"smooth",     settings->pitch_smooth_kernel_size                         },
        {"capacity",   settings->singerSessionCacheCapacity                       },
        {"timeout",    settings->singerSessionIdleTimeoutSeconds                  },
        {"cacheText",  cacheDescription()                                         },
        {"canScan",    m_scanState == ScanState::Ready                            },
        {"canClean",   m_scanState == ScanState::Ready && !m_cache.files.isEmpty()}
    };
}

QVariantMap InferencePage::choices() const {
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
        {"provider", providers },
        {"gpu",      devices   },
        {"sampling", sampling  },
        {"capacity", capacities},
        {"timeout",  timeouts  }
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
    if (m_devices.isEmpty() && save(QStringLiteral("provider"), QStringLiteral("CPU"), false))
        Toast::show(
            tr("No available GPU found. The execution provider has been switched back to CPU."));
}

bool InferencePage::commit(const QString &key, const QVariant &value) {
    return save(key, value, true);
}

bool InferencePage::save(const QString &key, const QVariant &value, bool prompt) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return fail(snapshot.getError().message);
    auto settings = snapshot.get().inference;
    if (key == QStringLiteral("provider"))
        settings.executionProvider = value.toString();
    else if (key == QStringLiteral("gpu")) {
        if (m_detecting || m_devices.isEmpty())
            return false;
        const auto id = value.toString();
        const auto found = std::ranges::find(m_devices, id, &GpuInfo::deviceId);
        if (!id.isEmpty() && found == m_devices.cend())
            return false;
        settings.selectedGpuId = id;
        settings.selectedGpuIndex = id.isEmpty() ? -1 : found->index;
    } else if (key == QStringLiteral("sampling")) {
        bool ok = false;
        const int steps = QLocale().toInt(value.toString(), &ok);
        if (!ok || steps < 1 || steps > 1000)
            return false;
        settings.samplingSteps = steps;
    } else if (key == QStringLiteral("depth"))
        settings.depth = value.toDouble();
    else if (key == QStringLiteral("vocoder"))
        settings.runVocoderOnCpu = value.toBool();
    else if (key == QStringLiteral("automatic"))
        settings.autoStartInference = value.toBool();
    else if (key == QStringLiteral("lookahead"))
        settings.playbackLookaheadSeconds = value.toInt();
    else if (key == QStringLiteral("smooth"))
        settings.pitchSmoothKernelSize = value.toInt();
    else if (key == QStringLiteral("capacity"))
        settings.singerSessionCacheCapacity = value.toInt();
    else if (key == QStringLiteral("timeout"))
        settings.singerSessionIdleTimeoutSeconds = value.toInt();
    else
        return false;
    const auto result = runtime->settings().updateInference({}, settings);
    if (!result)
        return fail(result.getError().message);
    emit valuesChanged();
    if (prompt && (settings.executionProvider != snapshot.get().inference.executionProvider ||
                   settings.runVocoderOnCpu != snapshot.get().inference.runVocoderOnCpu)) {
        auto *dialog = new RestartDialog(tr("The settings will take effect after restarting the "
                                            "app. Do you want to restart now?"),
                                         true, m_host);
        dialog->show();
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

void InferencePage::trigger(const QString &key) {
    if (key == QStringLiteral("cacheFolder"))
        QM::reveal(appOptions->inference()->cacheDirectory);
    else if (key == QStringLiteral("cacheScan") && m_scanState == ScanState::Ready)
        startCacheScan();
    else if (key == QStringLiteral("cacheClean") && m_scanState == ScanState::Ready &&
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
    dialog.setAttribute(Qt::WA_DeleteOnClose, false);
    dialog.addButton(tr("Cancel"), 0, QDialogButtonBox::RejectRole);
    dialog.addAccentButton(tr("Clean Up"), 1, QDialogButtonBox::AcceptRole);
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
