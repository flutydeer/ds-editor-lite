#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QQuickWindow>
#include <QSaveFile>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QThread>
#include <QTimer>
#include <rhi/qrhi.h>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <psapi.h>
#  include <d3d11.h>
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
#include <utility>

namespace {
#ifdef Q_OS_WIN
    ID3D11Device *d3d11Device(QRhi &rhi) {
        const auto *handles = static_cast<const QRhiD3D11NativeHandles *>(rhi.nativeHandles());
        return handles ? static_cast<ID3D11Device *>(handles->dev) : nullptr;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter3> d3d11Adapter(ID3D11Device *device) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> base;
        ComPtr<IDXGIAdapter3> adapter;
        if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) &&
            SUCCEEDED(dxgiDevice->GetAdapter(&base)))
            base.As(&adapter);
        return adapter;
    }
#endif

    QString deviceClass(QRhi &rhi) {
        switch (rhi.driverInfo().deviceType) {
            case QRhiDriverInfo::IntegratedDevice: return QStringLiteral("integrated");
            case QRhiDriverInfo::DiscreteDevice:   return QStringLiteral("discrete");
            case QRhiDriverInfo::ExternalDevice:   return QStringLiteral("external");
            case QRhiDriverInfo::VirtualDevice:    return QStringLiteral("virtual");
            case QRhiDriverInfo::CpuDevice:        return QStringLiteral("cpu");
            default:                               break;
        }
#ifdef Q_OS_WIN
        if (rhi.backend() == QRhi::D3D11) {
            auto *device = d3d11Device(rhi);
            const auto adapter = d3d11Adapter(device);
            DXGI_ADAPTER_DESC1 desc{};
            if (adapter && SUCCEEDED(adapter->GetDesc1(&desc)) &&
                (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                return QStringLiteral("cpu");
            D3D11_FEATURE_DATA_D3D11_OPTIONS2 options{};
            if (device && SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2,
                                                                 &options, sizeof(options))))
                return options.UnifiedMemoryArchitecture ? QStringLiteral("integrated")
                                                         : QStringLiteral("discrete");
        }
#endif
        return QStringLiteral("unknown");
    }

    QJsonObject processMemory() {
#if defined(Q_OS_WIN)
        PROCESS_MEMORY_COUNTERS_EX counters{};
        if (GetProcessMemoryInfo(GetCurrentProcess(),
                                 reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                                 sizeof(counters)))
            return {{"residentBytes", qint64(counters.WorkingSetSize)},
                    {"privateCommittedBytes", qint64(counters.PrivateUsage)}};
#elif defined(Q_OS_MACOS)
        mach_task_basic_info_data_t info{};
        mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
        if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                      reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
            return {{"residentBytes", static_cast<qint64>(info.resident_size)}};
#elif defined(Q_OS_LINUX)
        QFile status(QStringLiteral("/proc/self/status"));
        if (status.open(QIODevice::ReadOnly)) {
            const auto lines = status.readAll().split('\n');
            for (const auto &line : lines) {
                if (line.startsWith("VmRSS:")) {
                    const auto kib = line.simplified().split(' ').value(1).toLongLong();
                    return {{"residentBytes", kib * 1024}};
                }
            }
        }
#endif
        return {};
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
            const auto memoryAdapter = d3d11Adapter(d3d11Device(*rhi));
            if (!memoryAdapter)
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

    // Graphics allocations and the device belong to the scene graph thread.
    struct FrameMemory {
        QMutex mutex;
        QJsonArray samples;
        QJsonObject device;
        std::atomic_bool requested = true;
        qsizetype pending = 0;

        void sample(qint64 time) {
            auto sample = processMemory();
            if (sample.isEmpty())
                return;
            sample.insert("elapsedMs", time);
            const QMutexLocker lock(&mutex);
            samples.append(sample);
            requested.store(true);
        }

        void render(QQuickWindow &window) {
            if (!requested.exchange(false))
                return;
            auto *rhi = window.rhi();
            const QMutexLocker lock(&mutex);
            if (device.isEmpty()) {
                if (rhi) {
                    device.insert("api", QString::fromLatin1(rhi->backendName()));
                    device.insert("deviceClass", deviceClass(*rhi));
                } else if (window.rendererInterface()->graphicsApi() ==
                           QSGRendererInterface::Software) {
                    device.insert("api", QStringLiteral("Software"));
                    device.insert("deviceClass", QStringLiteral("cpu"));
                }
                device.insert("threadedSceneGraph", QThread::currentThread() != window.thread());
            }
            if (pending == samples.size())
                return;
            QJsonObject graphics;
            recordGraphicsMemory(graphics, rhi);
            for (; pending < samples.size(); ++pending) {
                auto sample = samples.at(pending).toObject();
                for (auto it = graphics.begin(); it != graphics.end(); ++it)
                    sample.insert(it.key(), it.value());
                samples.replace(pending, sample);
            }
        }
    };

    struct ProfileFrame {
        qint64 request, submittedNs;
        double preparationMs;
        qint64 syncNs, renderingNs;
    };

    struct FrameLog {
        std::atomic<qint64> issued = 0;
        std::atomic_bool complete = false;
        // The render thread owns this history until it publishes the final frame.
        qint64 synchronized = 0;
        double preparationMs = 0;
        QList<ProfileFrame> frames;
#ifdef Q_OS_WIN
        LARGE_INTEGER lastSubmissionQpc{};
#endif
    };

    QJsonObject measure(PianoRollCanvasItem &canvas, int clipLength, bool navigate, int requests,
                        QJsonObject &renderer) {
        constexpr int cadenceMs = 16;
        constexpr int warmup = 48;
        const auto totalRequests = qint64(warmup) + requests;
        QEventLoop loop;
        QElapsedTimer clock;
        clock.start();
        QTimer ticker, deadline;
        ticker.setTimerType(Qt::PreciseTimer);
        ticker.setInterval(cadenceMs);
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
        qint64 issued = 0;
        auto *window = canvas.window();
        auto *focusOwner = quickItemWindow(&canvas);
        int activeRequests = 0;
#ifdef Q_OS_WIN
        HWND foregroundTarget = nullptr;
        if (focusOwner && QGuiApplication::platformName() == QStringLiteral("windows"))
            foregroundTarget = reinterpret_cast<HWND>(focusOwner->winId());
        int foregroundRequests = 0;
#endif
        const auto previousTiming = canvas.preparationTimingEnabled();
        const auto restoreTiming =
            qScopeGuard([&] { canvas.setPreparationTimingEnabled(previousTiming); });
        canvas.setPreparationTimingEnabled(true);
        struct Stage {
            std::chrono::steady_clock::time_point start;
            qint64 lastElapsedNs = 0;
        };
        const auto observe = [&](auto begin, auto end) {
            auto span = std::make_shared<Stage>();
            QObject::connect(
                window, begin, &loop,
                [span] { span->start = std::chrono::steady_clock::now(); }, Qt::DirectConnection);
            QObject::connect(
                window, end, &loop,
                [span] {
                    const auto elapsed = std::chrono::steady_clock::now() - span->start;
                    span->lastElapsedNs =
                        std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
                },
                Qt::DirectConnection);
            return span;
        };
        const auto sync = observe(&QQuickWindow::beforeSynchronizing,
                                  &QQuickWindow::afterSynchronizing);
        const auto rendering =
            observe(&QQuickWindow::beforeRendering, &QQuickWindow::afterRendering);
#ifdef Q_OS_WIN
        LARGE_INTEGER firstRequestQpc{};
#endif
        QList<qint64> requestTimes;
        QList<double> inputDurations, requestIntervals;
        const auto log = std::make_shared<FrameLog>();
        QObject::connect(
            window, &QQuickWindow::beforeSynchronizing, &loop,
            [log, &canvas] {
                // The GUI thread is blocked while the scene graph consumes this request.
                log->synchronized = log->issued.load(std::memory_order_acquire);
                log->preparationMs = canvas.preparationTimeMs();
            },
            Qt::DirectConnection);
        const auto memory = std::make_shared<FrameMemory>();
        QObject::connect(window, &QQuickWindow::afterRendering, &loop,
                         [=] { memory->render(*window); }, Qt::DirectConnection);
        const auto frameEnd = window->rendererInterface()->graphicsApi() ==
                                      QSGRendererInterface::Software
                                  ? &QQuickWindow::afterRendering
                                  : &QQuickWindow::afterFrameEnd;
        QObject::connect(
            window, frameEnd, &loop,
            [=] {
                const auto request = log->synchronized;
                if (request <= warmup ||
                    (!log->frames.isEmpty() && request == log->frames.constLast().request))
                    return;
                log->frames.append({request, clock.nsecsElapsed(), log->preparationMs,
                                    sync->lastElapsedNs, rendering->lastElapsedNs});
                if (request != totalRequests)
                    return;
#ifdef Q_OS_WIN
                QueryPerformanceCounter(&log->lastSubmissionQpc);
#endif
                log->complete.store(true, std::memory_order_release);
            },
            Qt::DirectConnection);
        QObject::connect(window, frameEnd, &loop, [&] {
            if (log->complete.load(std::memory_order_acquire))
                loop.quit();
        });
        QObject::connect(&ticker, &QTimer::timeout, &loop, [&] {
            if (issued == warmup) {
                memory->sample(clock.elapsed());
#ifdef Q_OS_WIN
                QueryPerformanceCounter(&firstRequestQpc);
#endif
            }
            const auto now = clock.nsecsElapsed();
            if (issued >= warmup) {
                if (focusOwner && QGuiApplication::focusWindow() == focusOwner)
                    ++activeRequests;
#ifdef Q_OS_WIN
                if (foregroundTarget && GetForegroundWindow() == foregroundTarget)
                    ++foregroundRequests;
#endif
                if (!requestTimes.isEmpty())
                    requestIntervals.append((now - requestTimes.constLast()) / 1e6);
                requestTimes.append(now);
            }
            ++issued;
            const auto phase = issued * (2.0 * std::numbers::pi / 90.0);
            if (navigate) {
                canvas.setViewScale(0.4 + 0.22 * std::cos(phase), 1.0);
                canvas.centerAt(clipLength * (0.5 + 0.30 * std::sin(phase)), 60);
            }
            const auto start = canvas.startTick(), end = canvas.endTick();
            canvas.setPlaybackPosition(start + (end - start) * (0.5 + 0.4 * std::sin(phase)));
            log->issued.store(issued, std::memory_order_release);
            if (issued > warmup)
                inputDurations.append((clock.nsecsElapsed() - now) / 1e6);
            if (issued > warmup && (issued - warmup) % 30 == 0)
                memory->sample(clock.elapsed());
            if (issued == totalRequests)
                ticker.stop();
        });
        const auto budgetMs = std::clamp<qint64>(totalRequests * cadenceMs * 4, 30000,
                                                 std::numeric_limits<int>::max());
        deadline.start(int(budgetMs));
        ticker.start();
        loop.exec();
        memory->sample(clock.elapsed());
        const QMutexLocker memoryLock(&memory->mutex);
        if (!deadline.isActive() || !log->complete.load(std::memory_order_acquire) ||
            memory->samples.isEmpty())
            throw std::runtime_error("Editor frame profile did not collect a complete sample");
        renderer = memory->device;
        QList<double> latency, oldestLatency, intervals;
        QList<double> preparationDurations, syncDurations, renderingDurations;
        qsizetype firstUnsubmitted = 0;
        qint64 previousSubmission = -1;
        for (const auto &frame : std::as_const(log->frames)) {
            const qsizetype latest = frame.request - warmup - 1;
            latency.append((frame.submittedNs - requestTimes.at(latest)) / 1e6);
            oldestLatency.append((frame.submittedNs - requestTimes.at(firstUnsubmitted)) / 1e6);
            if (previousSubmission >= 0)
                intervals.append((frame.submittedNs - previousSubmission) / 1e6);
            previousSubmission = frame.submittedNs;
            firstUnsubmitted = latest + 1;
            preparationDurations.append(frame.preparationMs);
            if (frame.syncNs > 0)
                syncDurations.append(frame.syncNs / 1e6);
            if (frame.renderingNs > 0)
                renderingDurations.append(frame.renderingNs / 1e6);
        }
        QJsonObject result{
            {"cadenceMs",                   cadenceMs                     },
            {"warmupRequests",              warmup                        },
            {"requests",                    requests                      },
            {"activeWindowRequests",        activeRequests                },
            {"coalescedRequests",           requests - log->frames.size() },
            {"requestToSubmissionMs",       distribution(latency)         },
            {"oldestRequestToSubmissionMs", distribution(oldestLatency)   },
            {"requestIntervalMs",           distribution(requestIntervals)},
            {"submissionIntervalMs",        distribution(intervals)       },
            {"inputHandlerMs",              distribution(inputDurations)      },
            {"canvasPreparationMs",         distribution(preparationDurations)},
            {"sceneGraphSynchronizationMs", distribution(syncDurations)       },
            {"sceneGraphRenderRecordingMs", distribution(renderingDurations)  },
            {"memory",                      memory->samples               }
        };
#ifdef Q_OS_WIN
        if (foregroundTarget)
            result.insert("foregroundWindowRequests", foregroundRequests);
        // ETW presentation events use the same system-wide performance counter.
        LARGE_INTEGER frequency{};
        if (firstRequestQpc.QuadPart && log->lastSubmissionQpc.QuadPart &&
            QueryPerformanceFrequency(&frequency)) {
            result.insert("firstRequestQpc", firstRequestQpc.QuadPart);
            result.insert("lastSubmissionQpc", log->lastSubmissionQpc.QuadPart);
            result.insert("qpcFrequencyHz", frequency.QuadPart);
        }
#endif
        return result;
    }
}

static void recordEditorFrameProfile(PianoRollCanvasItem &canvas, const QString &path, int clipLength,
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
    report.insert("dpr", canvas.window()->effectiveDevicePixelRatio());
    QJsonObject renderer;
    report.insert("playhead", measure(canvas, clipLength, false, requests, renderer));
    report.insert("panZoom", measure(canvas, clipLength, true, requests, renderer));
    for (auto it = renderer.begin(); it != renderer.end(); ++it)
        report.insert(it.key(), it.value());
    QSaveFile output(path);
    const auto bytes = QJsonDocument(report).toJson();
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() ||
        !output.commit())
        throw std::runtime_error("Cannot save editor frame profile");
}

void ApplicationGuiTests::profileEditorFrames(const QString &profilePath,
                                               const QString &pitchProfilePath) {
    // Match the visible timeline used for editor captures without changing saved preferences.
    const QScopedValueRollback timeLane(appOptions->appearance()->showTimeLane, true);
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *editor = window.editor()->clipEditorView();
    QVERIFY(editor);
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    constexpr int noteCount = 1536, spacing = 30;
    constexpr int clipLength = noteCount * spacing;
    Automation::ClipDraftDto dense;
    dense.type = Automation::ClipDraftDto::Type::Singing;
    dense.properties.name = QStringLiteral("Keyboard and pitch");
    dense.properties.length = dense.properties.clipLen = clipLength;
    dense.notes.reserve(noteCount);
    for (int index = 0; index < noteCount; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = index * spacing;
        note.length = spacing - 3;
        note.keyIndex = 48 + index % 24;
        note.lyric = index % 2 ? QStringLiteral("la") : QStringLiteral("na");
        note.language = QStringLiteral("eng");
        dense.notes.append(note);
    }
    Automation::TrackDraftDto track;
    track.clips.append(std::move(dense));
    const auto trackIndex = context->m_appModel->tracks().size();
    QVERIFY(runtime.project().insertTrack(commandContext(), trackIndex, track));
    const auto &clips = context->m_appModel->tracks().last()->clips();
    QCOMPARE(clips.count(), 1);
    auto *clip = qobject_cast<SingingClip *>(*clips.begin());
    QVERIFY(clip);
    QCOMPARE(clip->notes().count(), noteCount);
    QVERIFY(window.setEditorPanelVisibility(false, true));
    editor->onActiveClipChanged(clip->id());
    QVERIFY(editor->setRegionVisibility(true, false));
    auto *canvas = editor->pianoRollView()->canvas();
    QTRY_VERIFY(canvas && canvas->isVisible());
    auto *surface = canvas->window();
    QVERIFY(surface && surface->isVisible());
    std::unique_ptr<QQuickWindow> nativeWindow;
    if (qEnvironmentVariableIntValue("LITE_EDITOR_FRAME_PROFILE_NATIVE_WINDOW")) {
        nativeWindow = std::make_unique<QQuickWindow>();
        nativeWindow->setTitle(QStringLiteral("Editor frame profile"));
        nativeWindow->setScreen(surface->screen());
        nativeWindow->setFlags(Qt::Window | Qt::FramelessWindowHint);
        const auto size = canvas->size();
        nativeWindow->setGeometry(QRect(canvas->mapToGlobal(QPointF()).toPoint(),
                                        size.toSize()));
        canvas = new PianoRollCanvasItem(nativeWindow->contentItem());
        canvas->setSize(size);
        canvas->setCanvasFont(QGuiApplication::font());
        canvas->setDataContext(clip);
        canvas->setTrackColorIndex(context->m_appModel->tracks().last()->colorIndex());
        window.hide();
        nativeWindow->show();
        QVERIFY(QTest::qWaitForWindowExposed(nativeWindow.get()));
        nativeWindow->requestActivate();
    }
    QVERIFY(canvas->accessibleLabel().contains(clip->name()));
    const auto surfaceType = QStringLiteral("QQuickWindow");
    if (!profilePath.isEmpty()) {
        recordEditorFrameProfile(*canvas, profilePath, clipLength,
                                 {{"notes", noteCount}, {"surface", surfaceType}});
    }
    if (!pitchProfilePath.isEmpty()) {
        Automation::CurveDraftDto contour;
        for (int tick = 0; tick < clipLength; tick += contour.step) {
            const auto phase = 2 * std::numbers::pi * tick / 1440.0;
            contour.values.append(qRound(6000 + 420 * std::sin(phase) +
                                         36 * std::sin(13 * phase)));
        }
        Automation::CurveDraftDto guide;
        guide.type = Automation::CurveDraftDto::Type::Anchor;
        for (int tick = 0; tick < clipLength; tick += 240)
            guide.nodes.append({tick, contour.values.at(tick / contour.step) + 50,
                                AnchorNode::Hermite});
        const auto denseId = Automation::ClipId(clip->id());
        QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                      ParamInfo::Pitch, Param::Original,
                                                      {contour}));
        QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                      ParamInfo::Pitch, Param::Edited,
                                                      {guide}));
        canvas->setEditMode(ClipEditorGlobal::DrawPitch);
        recordEditorFrameProfile(*canvas, pitchProfilePath, clipLength,
                                 {{"notes", noteCount}, {"surface", surfaceType},
                                  {"pitchSamples", contour.values.size()},
                                  {"anchorNodes", guide.nodes.size()}});
    }
}
