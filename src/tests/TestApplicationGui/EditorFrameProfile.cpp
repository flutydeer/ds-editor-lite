#include "EditorFrameProfile.h"

#include "UI/Views/ClipEditor/PianoRoll/PianoRollRhiWidget.h"
#include "UI/Views/Common/EditorCanvasItem.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTimer>
#include <rhi/qrhi.h>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <psapi.h>
#  include <dxgi1_4.h>
#  include <wrl/client.h>
#  include <rhi/qrhi_platform.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>

namespace {
    QString deviceClass(QRhiDriverInfo::DeviceType type) {
        switch (type) {
            case QRhiDriverInfo::IntegratedDevice: return QStringLiteral("integrated");
            case QRhiDriverInfo::DiscreteDevice:   return QStringLiteral("discrete");
            case QRhiDriverInfo::ExternalDevice:   return QStringLiteral("external");
            case QRhiDriverInfo::VirtualDevice:    return QStringLiteral("virtual");
            case QRhiDriverInfo::CpuDevice:        return QStringLiteral("cpu");
            default:                               return QStringLiteral("unknown");
        }
    }

    qint64 residentBytes() {
#if defined(Q_OS_WIN)
        PROCESS_MEMORY_COUNTERS counters{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
            return static_cast<qint64>(counters.WorkingSetSize);
#elif defined(Q_OS_MACOS)
        mach_task_basic_info_data_t info{};
        mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
        if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                      reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
            return static_cast<qint64>(info.resident_size);
#elif defined(Q_OS_LINUX)
        QFile status(QStringLiteral("/proc/self/status"));
        if (status.open(QIODevice::ReadOnly)) {
            const auto lines = status.readAll().split('\n');
            for (const auto &line : lines) {
                if (line.startsWith("VmRSS:"))
                    return line.simplified().split(' ').value(1).toLongLong() * 1024;
            }
        }
#endif
        return -1;
    }

    void recordGraphicsMemory(QJsonObject &sample, QRhi *rhi) {
        if (!rhi)
            return;
        if (rhi->backend() == QRhi::Vulkan || rhi->backend() == QRhi::D3D12) {
            const auto stats = rhi->statistics();
            sample.insert("graphicsAllocatorUsedBytes", qint64(stats.usedBytes));
            sample.insert("graphicsAllocatorUnusedBytes", qint64(stats.unusedBytes));
            if (stats.totalUsageBytes)
                sample.insert("graphicsLocalBytes", qint64(stats.totalUsageBytes));
        }
#ifdef Q_OS_WIN
        if (rhi->backend() == QRhi::D3D11) {
            using Microsoft::WRL::ComPtr;
            const auto *handles = static_cast<const QRhiD3D11NativeHandles *>(rhi->nativeHandles());
            auto *device = handles ? static_cast<IUnknown *>(handles->dev) : nullptr;
            ComPtr<IDXGIDevice> dxgiDevice;
            ComPtr<IDXGIAdapter> adapter;
            ComPtr<IDXGIAdapter3> memoryAdapter;
            if (!device || FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) ||
                FAILED(dxgiDevice->GetAdapter(&adapter)) || FAILED(adapter.As(&memoryAdapter)))
                return;
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(
                    memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
                sample.insert("graphicsLocalBytes", qint64(info.CurrentUsage));
            if (SUCCEEDED(memoryAdapter->QueryVideoMemoryInfo(
                    0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info)))
                sample.insert("graphicsNonLocalBytes", qint64(info.CurrentUsage));
        }
#endif
    }

    QJsonObject distribution(QList<double> samples) {
        if (samples.isEmpty())
            return {};
        std::sort(samples.begin(), samples.end());
        const auto percentile = [&](double fraction) {
            return samples.at(qCeil(fraction * samples.size()) - 1);
        };
        return {{"count", samples.size()}, {"p50", percentile(0.5)}, {"p95", percentile(0.95)},
                {"p99", percentile(0.99)}, {"maximum", samples.last()}};
    }

    QJsonObject measure(PianoRollRhiWidget &canvas, int clipLength, bool navigate, int requests) {
        constexpr int cadenceMs = 16;
        constexpr int warmup = 48;
        const auto totalRequests = qint64(warmup) + requests;
        QEventLoop loop;
        QElapsedTimer clock;
        QTimer ticker, deadline;
        ticker.setTimerType(Qt::PreciseTimer);
        ticker.setInterval(cadenceMs);
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
        qint64 issued = 0;
        auto *item = static_cast<EditorCanvasItem *>(canvas.rootObject());
        const auto previousTiming = item->preparationTimingEnabled();
        const auto restoreTiming =
            qScopeGuard([=] { item->setPreparationTimingEnabled(previousTiming); });
        item->setPreparationTimingEnabled(true);
        struct Stage {
            std::chrono::steady_clock::time_point start;
            std::atomic<qint64> lastElapsedNs = 0;
        };
        const auto observe = [&](auto begin, auto end) {
            auto span = std::make_shared<Stage>();
            QObject::connect(
                canvas.quickWindow(), begin, &loop,
                [span] { span->start = std::chrono::steady_clock::now(); }, Qt::DirectConnection);
            QObject::connect(
                canvas.quickWindow(), end, &loop,
                [span] {
                    const auto elapsed = std::chrono::steady_clock::now() - span->start;
                    span->lastElapsedNs.store(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count(),
                        std::memory_order_relaxed);
                },
                Qt::DirectConnection);
            return span;
        };
        const auto sync = observe(&QQuickWindow::beforeSynchronizing,
                                  &QQuickWindow::afterSynchronizing);
        const auto rendering =
            observe(&QQuickWindow::beforeRendering, &QQuickWindow::afterRendering);
        int coalesced = 0;
        qint64 pending = -1, oldestPending = -1, previous = -1, previousRequest = -1;
#ifdef Q_OS_WIN
        LARGE_INTEGER firstRequestQpc{}, lastSubmissionQpc{};
#endif
        QList<double> latency, oldestLatency, intervals, requestIntervals;
        QList<double> inputDurations, preparationDurations, syncDurations, renderingDurations;
        QJsonArray memory;
        const auto sampleMemory = [&] {
            const auto bytes = residentBytes();
            if (bytes > 0) {
                QJsonObject sample{
                    {"elapsedMs",     clock.elapsed()},
                    {"residentBytes", bytes          }
                };
                recordGraphicsMemory(sample, canvas.quickWindow()->rhi());
                memory.append(sample);
            }
        };
        QObject::connect(&canvas, &EditorRhiWidget::frameSubmitted, &loop, [&] {
            if (pending < 0)
                return;
            const auto now = clock.nsecsElapsed();
            if (issued > warmup) {
                preparationDurations.append(item->preparationTimeMs());
                const auto syncNs = sync->lastElapsedNs.load(std::memory_order_relaxed);
                const auto renderingNs = rendering->lastElapsedNs.load(std::memory_order_relaxed);
                if (syncNs > 0)
                    syncDurations.append(syncNs / 1e6);
                if (renderingNs > 0)
                    renderingDurations.append(renderingNs / 1e6);
                latency.append((now - pending) / 1e6);
                oldestLatency.append((now - oldestPending) / 1e6);
                if (previous >= 0)
                    intervals.append((now - previous) / 1e6);
                previous = now;
            }
            pending = -1;
            oldestPending = -1;
            if (issued == totalRequests) {
#ifdef Q_OS_WIN
                QueryPerformanceCounter(&lastSubmissionQpc);
#endif
                loop.quit();
            }
        });
        QObject::connect(&ticker, &QTimer::timeout, &loop, [&] {
            if (issued == warmup) {
                sampleMemory();
#ifdef Q_OS_WIN
                QueryPerformanceCounter(&firstRequestQpc);
#endif
            }
            const auto now = clock.nsecsElapsed();
            if (issued >= warmup) {
                if (previousRequest >= 0) {
                    requestIntervals.append((now - previousRequest) / 1e6);
                    if (pending >= 0)
                        ++coalesced;
                }
                previousRequest = now;
            }
            if (pending < 0 || issued == warmup)
                oldestPending = now;
            pending = now;
            ++issued;
            const auto phase = issued * (2.0 * std::numbers::pi / 90.0);
            if (navigate) {
                canvas.setViewScale(0.4 + 0.22 * std::cos(phase), 1.0);
                canvas.centerAt(clipLength * (0.5 + 0.30 * std::sin(phase)), 60);
            }
            const auto start = canvas.startTick(), end = canvas.endTick();
            canvas.setPlaybackPosition(start + (end - start) * (0.5 + 0.4 * std::sin(phase)));
            if (issued > warmup)
                inputDurations.append((clock.nsecsElapsed() - now) / 1e6);
            if (issued > warmup && (issued - warmup) % 30 == 0)
                sampleMemory();
            if (issued == totalRequests)
                ticker.stop();
        });
        clock.start();
        const auto budgetMs = std::clamp<qint64>(totalRequests * cadenceMs * 4, 30000,
                                                 std::numeric_limits<int>::max());
        deadline.start(int(budgetMs));
        ticker.start();
        loop.exec();
        if (!deadline.isActive() || latency.isEmpty() || memory.isEmpty())
            throw std::runtime_error("Editor frame profile did not collect a complete sample");
        sampleMemory();
        QJsonObject result{
            {"cadenceMs",                   cadenceMs                     },
            {"warmupRequests",              warmup                        },
            {"requests",                    requests                      },
            {"coalescedRequests",           coalesced                     },
            {"requestToSubmissionMs",       distribution(latency)         },
            {"oldestRequestToSubmissionMs", distribution(oldestLatency)   },
            {"requestIntervalMs",           distribution(requestIntervals)},
            {"submissionIntervalMs",        distribution(intervals)       },
            {"inputHandlerMs",              distribution(inputDurations)      },
            {"canvasPreparationMs",         distribution(preparationDurations)},
            {"sceneGraphSynchronizationMs", distribution(syncDurations)       },
            {"sceneGraphRenderRecordingMs", distribution(renderingDurations)  },
            {"memory",                      memory                        }
        };
#ifdef Q_OS_WIN
        // ETW presentation events use the same system-wide performance counter.
        LARGE_INTEGER frequency{};
        if (firstRequestQpc.QuadPart && lastSubmissionQpc.QuadPart &&
            QueryPerformanceFrequency(&frequency)) {
            result.insert("firstRequestQpc", firstRequestQpc.QuadPart);
            result.insert("lastSubmissionQpc", lastSubmissionQpc.QuadPart);
            result.insert("qpcFrequencyHz", frequency.QuadPart);
        }
#endif
        return result;
    }
}

void recordEditorFrameProfile(PianoRollRhiWidget &canvas, const QString &path, int clipLength,
                              QJsonObject report) {
    int requests = 180;
    if (qEnvironmentVariableIsSet("LITE_EDITOR_FRAME_PROFILE_REQUESTS")) {
        bool ok = false;
        requests = qEnvironmentVariableIntValue("LITE_EDITOR_FRAME_PROFILE_REQUESTS", &ok);
        if (!ok || requests < 1)
            throw std::invalid_argument(
                "LITE_EDITOR_FRAME_PROFILE_REQUESTS must be a positive integer");
    }
    canvas.setAutoPageTurn(false);
    canvas.setViewScale(0.4, 1.0);
    canvas.centerAt(clipLength * 0.5, 60);
    report.insert("width", canvas.width());
    report.insert("height", canvas.height());
    report.insert("dpr", canvas.devicePixelRatioF());
    if (const auto *rhi = canvas.quickWindow()->rhi()) {
        report.insert("api", QString::fromLatin1(rhi->backendName()));
        report.insert("deviceClass", deviceClass(rhi->driverInfo().deviceType));
    } else if (canvas.quickWindow()->rendererInterface()->graphicsApi() ==
               QSGRendererInterface::Software) {
        report.insert("api", QStringLiteral("Qt Quick software"));
        report.insert("deviceClass", QStringLiteral("cpu"));
    }
    report.insert("playhead", measure(canvas, clipLength, false, requests));
    report.insert("panZoom", measure(canvas, clipLength, true, requests));
    QSaveFile output(path);
    const auto bytes = QJsonDocument(report).toJson();
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() ||
        !output.commit())
        throw std::runtime_error("Cannot save editor frame profile");
}
