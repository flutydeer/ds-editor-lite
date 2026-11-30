#ifndef INFERENGINE_H
#define INFERENGINE_H

#define inferEngine InferEngine::instance()

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>

#include <lite/Core/Singleton.h>
#include <lite/ProjectModel/AppModel/SingerIdentifier.h>

#include <QReadWriteLock>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include <cstdint>

#include <synthrt/Core/SynthUnit.h>

#include <lite/SynthrtEngine/SingerPipeline.h>

#include "SingerSessionCache.h"

class GenericInferModel;
class InferParam;

struct InferEnginePaths {
    QString config;
    QString singerProvider;
    QString inferenceDriver;
    QString inferenceRuntime;
    QString inferenceInterpreter;
};

// Immutable startup snapshot captured on the application thread. The
// background initialization task reads only this value, never AppOptions or
// other GUI-owned state, and never publishes a correction over a setting the
// user changed while initialization was running.
struct InferEngineInitInput {
    QString executionProvider;
    int selectedGpuIndex = 0;
    QString selectedGpuId;
    QStringList packageSearchPaths;
    quint64 generation = 0;
};

class InferEngine final : public QObject {
    Q_OBJECT

private:
    explicit InferEngine(QObject *parent = nullptr);
    ~InferEngine() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(InferEngine)
    Q_DISABLE_COPY_MOVE(InferEngine)

public:
    bool initialized() const;
    bool isAboutToQuit() const noexcept;
    QString configPath() const;
    QString singerProviderPath() const;
    QString inferenceDriverPath() const;
    QString inferenceRuntimePath() const;
    QString inferenceInterpreterPath() const;

    /// Retain a singer pipeline across refreshes and track its catalog generation.
    class SingerPipelineLease final {
    public:
        SingerPipelineLease(std::shared_ptr<lite::synthrt::SingerPipeline> pipeline,
                            std::uint64_t generation);

        SingerPipelineLease(const SingerPipelineLease &) = delete;
        SingerPipelineLease &operator=(const SingerPipelineLease &) = delete;

        lite::synthrt::SingerPipeline *pipeline() const noexcept;

        bool isStale() const;

    private:
        std::shared_ptr<lite::synthrt::SingerPipeline> m_pipeline;
        std::uint64_t m_generation;
    };

    std::shared_ptr<SingerPipelineLease>
        acquireSingerSession(const SingerIdentifier &identifier) const;
    void retainSingerSessions(const QObject *owner, const QSet<SingerIdentifier> &identifiers);

    // Kicks off asynchronous initialization; called by the owner after
    // construction.
    void startInitialization();

private:
    using SingerSessionHandleList = SingerSessionCache<SingerPipelineLease>::HandleList;

    friend class InitInferEngineTask;
    friend class InferDurationTask;
    friend class InferPitchTask;
    friend class InferVarianceTask;
    friend class InferAcousticTask;
    bool initialize(QString &error);
    void dispose();
    void evictSingerSessions();
    void scheduleSessionMaintenance();
    void runSessionMaintenance();
    void releaseSingerSessionsAsync(SingerSessionHandleList handles);
    void releaseDeselectedSingerSessionsAsync(SingerSessionHandleList handles);
    quint64 publishSingerSelection(const QSet<SingerIdentifier> &identifiers);

    // m_engineRwLock protects only the short publication of m_paths. It must
    // never be held while enumerating GPUs, loading plugins or creating an ORT
    // session: the GUI reads those same state flags during startup.
    /// Snapshot AppOptions on the application thread before worker initialization.
    struct StartOptions {
        QString executionProvider;
        QString selectedGpuId;
        QStringList packageSearchPaths;
    };

    mutable QReadWriteLock m_engineRwLock;
    StartOptions m_startOptions;
    std::once_flag m_initFlag{};
    // Short lock shared by initialize()/dispose() so a late initialization
    // result can never resurrect Ready after shutdown has begun. It is never
    // held across GPU enumeration or ORT work.
    std::mutex m_stateMutex;
    std::atomic<bool> m_initialized{false};
    std::atomic<bool> m_disposed{false};
    InferEnginePaths m_paths;
    InferEngineInitInput m_initInput;

    std::mutex m_singerSessionSelectionMutex;
    QSet<SingerIdentifier> m_latestSingerSelection;
    QHash<const QObject *, QSet<SingerIdentifier>> m_documentSingers;
    std::atomic<quint64> m_selectionGeneration{0};
    std::atomic<bool> m_sessionMaintenanceScheduled{false};
    std::atomic<bool> m_evictionRequested{false};
    std::size_t m_maintenanceCapacity = 0;
    std::chrono::seconds m_maintenanceIdleTimeout{0};
    mutable SingerSessionCache<SingerPipelineLease> m_singerSessions;
    QTimer m_singerSessionEvictionTimer;
    QThreadPool m_singerSessionReleasePool;
};


#endif // INFERENGINE_H
