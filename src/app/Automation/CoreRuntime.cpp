#include "CoreRuntime.h"

#include <QDebug>
#include <lite/Support/ObjectContext.h>

namespace Automation {
    namespace {
        DocumentRuntimeServices bindGenerationLifecycle(DocumentRuntimeServices services,
                                                        AudioExportAutomationFacade *audioExports,
                                                        ExtractionAutomationFacade *extractions) {
            Q_ASSERT(audioExports);
            Q_ASSERT(extractions);
            auto existing = std::move(services.beforeReplaceGeneration);
            services.beforeReplaceGeneration = [existing = std::move(existing), audioExports,
                                                extractions](const DocumentId &documentId) {
                if (existing)
                    existing(documentId);
                audioExports->discardDocumentGeneration(documentId);
                extractions->discardDocumentGeneration(documentId);
            };
            return services;
        }
    }

    CoreRuntime::CoreRuntime(
        AppModel *model, HistoryManager *historyManager, DocumentRuntimeServices documentServices,
        PlaybackRuntimeServices playbackServices, EditorRuntimeServices editorServices,
        SettingsRuntimeServices settingsServices, PresetRuntimeServices presetServices,
        PackageRuntimeServices packageServices, InferenceRuntimeServices inferenceServices,
        FileRuntimeServices fileServices, AudioExportRuntimeServices audioExportServices,
        ExtractionRuntimeServices extractionServices,
        ApplicationRuntimeServices applicationServices, std::optional<WindowId> windowId,
        ParameterRuntimeServices parameterServices,
        std::shared_ptr<AutomationTaskManager> sharedTasks)
        : m_session(model, historyManager), m_documentResolver(m_session),
          m_windowContext(std::move(windowId)), m_dispatcher(m_documentResolver, m_windowContext),
          m_sharedTasks(sharedTasks ? std::move(sharedTasks)
                                    : std::make_shared<AutomationTaskManager>()),
          m_taskManager(*m_sharedTasks),
          m_applicationFacade(m_dispatcher, std::move(applicationServices)),
          m_parameterFacade(m_dispatcher, m_committer, m_objectResolver,
                            std::move(parameterServices)),
          m_projectFacade(m_dispatcher, m_committer, m_objectResolver),
          m_noteFacade(m_dispatcher, m_committer, m_objectResolver),
          m_audioExportFacade(m_dispatcher, m_taskManager, std::move(audioExportServices)),
          m_extractionFacade(m_dispatcher, m_taskManager, m_objectResolver, m_parameterFacade,
                             m_projectFacade, m_noteFacade, std::move(extractionServices)),
          m_documentFacade(m_dispatcher, m_committer, m_taskManager,
                           bindGenerationLifecycle(std::move(documentServices),
                                                   &m_audioExportFacade, &m_extractionFacade)),
          m_facade(m_dispatcher, m_objectResolver, std::move(editorServices)),
          m_fileFacade(m_dispatcher, std::move(fileServices)),
          m_historyFacade(m_dispatcher, m_committer),
          m_inferenceFacade(m_dispatcher, m_committer, std::move(inferenceServices)),
          m_packageFacade(m_dispatcher, std::move(packageServices)),
          m_playbackFacade(m_dispatcher, m_committer, std::move(playbackServices)),
          m_presetFacade(m_dispatcher, std::move(presetServices)),
          m_settingsFacade(m_dispatcher, std::move(settingsServices)),
          m_taskFacade(m_dispatcher, m_taskManager), m_timelineFacade(m_dispatcher, m_committer) {
    }

    DocumentVersion CoreRuntime::documentVersion() const {
        return m_session.version();
    }

    const QString &CoreRuntime::documentPath() const {
        return m_session.path();
    }

    const FileSystem::FileVersion &CoreRuntime::documentFileVersion() const {
        return m_session.fileVersion();
    }

    bool CoreRuntime::documentBusy(const DocumentId &documentId) const {
        return documentId == m_session.documentId() && m_session.isBusy();
    }

    void CoreRuntime::commitShutdown() {
        if (m_shutdownCommitted.exchange(true, std::memory_order_acq_rel))
            return;
        // Closing is sticky inside the session, so an operation that was already in
        // flight cannot reopen the document through a replacement commit.
        m_session.commitClosing();
        m_taskManager.discardDocumentGeneration(m_session.documentId());
        // Diagnostics only, and deliberately after the fence: a log call that blocks on
        // a stuck process must not be able to delay the freeze itself.
        qInfo().noquote() << QStringLiteral(
            "[shutdown] document closed, the exit fence is committed");
    }

    bool CoreRuntime::shutdownCommitted() const {
        return m_shutdownCommitted.load(std::memory_order_acquire);
    }

    AutomationResult<CommandContext>
        CoreRuntime::documentWorkflowCommitContext(const DocumentVersion &generationAnchor) const {
        // A committed exit owns the document: no workflow may still obtain a commit
        // context, otherwise the permit would travel into a lower layer that only
        // reports a conflict later.
        if (shutdownCommitted())
            return AutomationError::documentBusy(m_session.documentId());
        const auto rebased =
            rebaseDocumentVersionWithinGeneration(generationAnchor, documentVersion());
        if (!rebased)
            return rebased.getError();
        return CommandContext{
            .expected = rebased.get(),
            .source = InvocationSource::TrustedGui,
        };
    }

    AutomationResult<CommandContext>
        CoreRuntime::derivedWritebackContext(const DocumentVersion &taskVersion,
                                             const bool validateOnly) const {
        // Task continuations write back long after they were admitted, so the fence
        // has to be re-checked here rather than only at admission time.
        if (shutdownCommitted())
            return AutomationError::documentBusy(m_session.documentId());
        const auto rebased = rebaseDocumentVersionWithinGeneration(taskVersion, documentVersion());
        if (!rebased)
            return rebased.getError();
        return CommandContext{
            .expected = rebased.get(),
            .validateOnly = validateOnly,
            .source = InvocationSource::InternalAutomation,
        };
    }

    const std::optional<WindowId> &CoreRuntime::windowId() const {
        return m_windowContext.windowId();
    }

    EditorAutomationFacade &CoreRuntime::facade() {
        return m_facade;
    }

    const EditorAutomationFacade &CoreRuntime::facade() const {
        return m_facade;
    }

    AutomationDispatcher &CoreRuntime::dispatcher() {
        return m_dispatcher;
    }

    ApplicationAutomationFacade &CoreRuntime::application() {
        return m_applicationFacade;
    }

    AudioExportAutomationFacade &CoreRuntime::audioExports() {
        return m_audioExportFacade;
    }

    DocumentAutomationFacade &CoreRuntime::documents() {
        return m_documentFacade;
    }

    ExtractionAutomationFacade &CoreRuntime::extractions() {
        return m_extractionFacade;
    }

    FileAutomationFacade &CoreRuntime::files() {
        return m_fileFacade;
    }

    HistoryAutomationFacade &CoreRuntime::history() {
        return m_historyFacade;
    }

    InferenceAutomationFacade &CoreRuntime::inference() {
        return m_inferenceFacade;
    }

    NoteAutomationFacade &CoreRuntime::notes() {
        return m_noteFacade;
    }

    PackageAutomationFacade &CoreRuntime::packages() {
        return m_packageFacade;
    }

    ParameterAutomationFacade &CoreRuntime::parameters() {
        return m_parameterFacade;
    }

    PlaybackAutomationFacade &CoreRuntime::playback() {
        return m_playbackFacade;
    }

    PresetAutomationFacade &CoreRuntime::presets() {
        return m_presetFacade;
    }

    ProjectAutomationFacade &CoreRuntime::project() {
        return m_projectFacade;
    }

    SettingsAutomationFacade &CoreRuntime::settings() {
        return m_settingsFacade;
    }

    TaskAutomationFacade &CoreRuntime::tasks() {
        return m_taskFacade;
    }

    AutomationTaskManager &CoreRuntime::automationTasks() {
        return m_taskManager;
    }

    TimelineAutomationFacade &CoreRuntime::timeline() {
        return m_timelineFacade;
    }

    void CoreRuntime::setModelUseDepth(const DocumentModelUse reason, const qsizetype depth) {
        const bool wasBusy = m_session.isBusy();
        m_session.setModelUseDepth(reason, depth);
        if (wasBusy && !m_session.isBusy())
            emit documentBecameIdle();
    }

    void CoreRuntime::whenDocumentIdle(const DocumentId &documentId, QObject *receiver,
                                       std::function<void()> apply) {
        const auto owner = ObjectContext::of(this);
        m_session.whenIdle(documentId, receiver, [owner, apply = std::move(apply)] {
            const SingletonRegistry::Scope scope(owner);
            apply();
        });
    }

    bool CoreRuntime::setDocumentBusy(const DocumentId &documentId, const bool busy) {
        if (busy) {
            if (documentId != m_session.documentId() ||
                (!m_documentBusyOwner.isNull() && m_documentBusyOwner != documentId)) {
                return false;
            }
            m_documentBusyOwner = documentId;
            m_session.setBusy(true);
            return true;
        }
        if (documentId.isNull() || documentId != m_documentBusyOwner)
            return false;
        m_documentBusyOwner = {};
        m_session.setBusy(false);
        if (!m_session.isBusy())
            emit documentBecameIdle();
        return true;
    }

} // namespace Automation
