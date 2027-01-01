#include "HeadlessOpenRequestQueue.h"

#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"
#include <lite/Support/ObjectContext.h>

#include <QEventLoop>
#include <QPointer>
#include <QTimer>

#include <utility>

HeadlessOpenRequestQueue::HeadlessOpenRequestQueue(
    Automation::CoreRuntime &runtime, const Automation::PublicAutomationHostServices &services)
    : m_runtime(runtime), m_services(services) {
}

namespace {
    constexpr qsizetype maxQueuedProjectPaths = 64;
}

AdmissionResult HeadlessOpenRequestQueue::take(const SingleInstanceRequest &request,
                                               const bool localStartup) {
    if (m_runtime.shutdownCommitted())
        return AdmissionResult::rejected(QStringLiteral("primary_shutting_down"));
    const auto incoming = request.command == SingleInstanceCommand::OpenProjects ||
                                  request.command == SingleInstanceCommand::ApplicationHandoff
                              ? request.paths.size()
                              : 0;
    if (!localStartup && incoming > 0 &&
        m_paths.size() + incoming > maxQueuedProjectPaths)
        return AdmissionResult::rejected(QStringLiteral("request_queue_full"));

    if (incoming > 0) {
        bool first = localStartup;
        for (const auto &path : request.paths) {
            m_paths.enqueue({DocumentWorkflowPathUtils::normalizedProjectPath(path), first});
            first = false;
        }
    }
    QTimer::singleShot(0, this, [this] { dispatchNext(); });
    return AdmissionResult::accepted();
}

void HeadlessOpenRequestQueue::waitUntilIdle() {
    if (!m_busy && m_paths.isEmpty())
        return;

    QEventLoop loop;
    m_idleCallback = [&loop] { loop.quit(); };
    loop.exec();
    m_idleCallback = {};
}

void HeadlessOpenRequestQueue::dispatchNext() {
    if (m_busy)
        return;
    // A dispatch that was already queued still runs after the coordinator stops
    // handing out requests. The exit commit is the only fence that survives that
    // ordering, so a queued open cannot reopen the document the host is leaving.
    if (m_runtime.shutdownCommitted()) {
        m_paths.clear();
        completeIdleWait();
        return;
    }

    while (!m_paths.isEmpty()) {
        const auto [path, initialDocument] = m_paths.dequeue();
        if (m_services.findOpenPath(path))
            continue;
        auto *target = initialDocument ? &m_runtime : m_services.createDocument();
        if (!target)
            continue;
        const SingletonRegistry::Scope scope(ObjectContext::of(target));
        Automation::PublicDocumentOpenRequest request;
        request.command = {
            .expected = target->documentVersion(),
            .source = Automation::InvocationSource::InternalAutomation,
        };
        request.canonicalPath = path;
        request.newDocument = !initialDocument;
        const auto created = request.command.expected;
        const auto accepted = m_services.bindDocument(*target).openDocument(request);
        if (!accepted) {
            if (!initialDocument)
                m_services.trackCreatedDocument(*target, created);
            qWarning() << "Headless external project open was rejected:" << path
                       << accepted.getError().message;
            continue;
        }
        if (accepted.get().validatedOnly || accepted.get().taskId.isNull()) {
            if (!initialDocument)
                m_services.trackCreatedDocument(*target, created);
            continue;
        }

        m_busy = true;
        m_services.trackOpen(*target, path, accepted.get().taskId);
        if (!initialDocument)
            m_services.trackCreatedDocument(*target, created, accepted.get().taskId);
        const QPointer<HeadlessOpenRequestQueue> guard(this);
        if (!target->automationTasks().addTerminalCallback(
                accepted.get().taskId, [guard](const auto &snapshot) {
                    if (!guard)
                        return;
                    QMetaObject::invokeMethod(
                        guard,
                        [guard, snapshot] {
                            if (guard)
                                guard->taskFinished(snapshot);
                        },
                        Qt::QueuedConnection);
                })) {
            m_busy = false;
            qWarning() << "Headless external project task disappeared before observation:"
                       << accepted.get().taskId.toString();
            continue;
        }
        return;
    }
    completeIdleWait();
}

void HeadlessOpenRequestQueue::taskFinished(const Automation::AutomationTaskSnapshot &snapshot) {
    m_busy = false;
    if (snapshot.state != Automation::AutomationTaskState::Succeeded) {
        qWarning() << "Headless external project open did not succeed:"
                   << snapshot.taskId.toString()
                   << (snapshot.error ? snapshot.error->message : QString());
    }
    QTimer::singleShot(0, this, [this] { dispatchNext(); });
}

void HeadlessOpenRequestQueue::completeIdleWait() {
    auto callback = std::exchange(m_idleCallback, {});
    if (callback)
        callback();
}
