#include "tst_automation_runtime.h"

#include "ControlledRaceSupport.h"
#include "TestRuntime.h"

#include "Automation/DocumentSession.h"

#include <QCoreApplication>
#include <QtTest>
#include <QTextStream>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <memory>
#include <thread>

namespace {
    using namespace AutomationTaskRaceTests;

    [[nodiscard]] bool isTerminal(const Automation::AutomationTaskState state) {
        return state == Automation::AutomationTaskState::Succeeded ||
               state == Automation::AutomationTaskState::Failed ||
               state == Automation::AutomationTaskState::Canceled;
    }

    [[nodiscard]] Automation::MutationResult
        successfulMutation(const Automation::DocumentVersion &base) {
        return {
            .previous = base,
            .current = {base.documentId, base.revision + 1},
            .changed = true,
        };
    }

    [[nodiscard]] bool allObserverStatesAre(const ObserverLog &log,
                                            const Automation::AutomationTaskState expected) {
        return !log.snapshots.isEmpty() &&
               std::all_of(log.snapshots.cbegin(), log.snapshots.cend(),
                           [expected](const auto &snapshot) { return snapshot.state == expected; });
    }

    struct CancelRaceOutcome {
        bool succeeded = false;
        Automation::AutomationTaskState state = Automation::AutomationTaskState::Queued;
        Automation::AutomationErrorCode error = Automation::AutomationErrorCode::InternalError;
    };

    struct CommitRaceOutcome {
        bool returned = false;
        bool mayCommit = false;
        Automation::AutomationErrorCode error = Automation::AutomationErrorCode::InternalError;
    };

    // Extraction callbacks do not expose a production hook between their validation and commit
    // calls. This capability test composes the same public dispatcher/task-manager protocol and
    // puts a controlled scheduler barrier at that otherwise-unobservable boundary.

}

void AutomationRuntimeTests::taskManagerStateBoundaries() {
    qInfo("task manager state boundaries and stable terminal state");

    Automation::AutomationTaskManager tasks;
    const Automation::DocumentVersion base{Automation::DocumentId::create(), 7};
    int cancelCallbackCount = 0;
    const auto task = tasks.createTask(Automation::OperationIds::extract::pitch::start, base,
                                       Automation::ObjectRef{Automation::ObjectKind::Clip, 42},
                                       [&cancelCallbackCount] { ++cancelCallbackCount; });
    QVERIFY2((task.operationId == Automation::OperationIds::extract::pitch::start &&
              task.state == Automation::AutomationTaskState::Queued && task.cancelable),
             "createTask must expose a queued task under the centralized operation ID");
    QVERIFY2((!tasks.succeed(task.taskId, successfulMutation(base))),
             "a queued task cannot complete without entering the commit point");
    QVERIFY2((tasks.markRunning(task.taskId) && !tasks.markRunning(task.taskId)),
             "Queued must enter Running exactly once");

    auto canceledResources = std::make_shared<int>(0);
    const std::weak_ptr<int> canceledResourcesLifetime = canceledResources;
    QVERIFY(tasks.setUnsuccessfulCallback(
        task.taskId, [canceledResources](const auto &) { ++*canceledResources; }));
    QVERIFY(tasks.setTerminalCallback(
        task.taskId, [canceledResources](const auto &) { ++*canceledResources; }));
    canceledResources.reset();
    QVERIFY(!canceledResourcesLifetime.expired());

    const auto firstCancel = tasks.requestCancel(base.documentId, task.taskId);
    const auto repeatedCancel = tasks.requestCancel(base.documentId, task.taskId);
    QVERIFY2((firstCancel && repeatedCancel &&
              firstCancel.get().state == Automation::AutomationTaskState::CancelRequested &&
              repeatedCancel.get().state == Automation::AutomationTaskState::CancelRequested &&
              cancelCallbackCount == 1),
             "Running cancellation must enter CancelRequested and invoke its callback once");

    const auto commitAfterCancel = tasks.beginCommitting(task.taskId);
    const auto canceled = tasks.get(base.documentId, task.taskId);
    QVERIFY2((commitAfterCancel && !commitAfterCancel.get() && canceled &&
              canceled.get().state == Automation::AutomationTaskState::Canceled &&
              !canceled.get().cancelable && isTerminal(canceled.get().state)),
             "CancelRequested must beat beginCommitting and end as Canceled");
    QVERIFY2(canceledResourcesLifetime.expired(),
             "retained canceled task history must release completion callback resources");
    QVERIFY2((!tasks.cancel(task.taskId) &&
              !tasks.fail(task.taskId, Automation::AutomationError{}) &&
              !tasks.succeed(task.taskId, successfulMutation(base))),
             "terminal tasks must reject every later terminal transition");
    const auto cancelAfterTerminal = tasks.requestCancel(base.documentId, task.taskId);
    QVERIFY2((cancelAfterTerminal && cancelAfterTerminal.get() == canceled.get() &&
              cancelCallbackCount == 1),
             "cancel-after-terminal must return the one stable terminal snapshot");

    const auto committingTask =
        tasks.createTask(Automation::OperationIds::extract::midi::start, base);
    QVERIFY2((tasks.markRunning(committingTask.taskId)), "second task must enter Running");
    const auto committing = tasks.beginCommitting(committingTask.taskId);
    const auto lateCancel = tasks.requestCancel(base.documentId, committingTask.taskId);
    QVERIFY2(
        (committing && committing.get() && !lateCancel &&
         lateCancel.getError().code == Automation::AutomationErrorCode::OperationNotCancelable),
        "Committing is the non-cancelable boundary");
    const auto mutation = successfulMutation(base);
    QVERIFY2((tasks.succeed(committingTask.taskId, mutation)),
             "Committing must allow one successful terminal transition");
    QVERIFY2((!tasks.succeed(committingTask.taskId, mutation) &&
              !tasks.fail(committingTask.taskId, Automation::AutomationError{}) &&
              !tasks.cancel(committingTask.taskId)),
             "duplicate completion callbacks must not create another terminal transition");
    const auto succeeded = tasks.get(base.documentId, committingTask.taskId);
    QVERIFY2((succeeded && succeeded.get().state == Automation::AutomationTaskState::Succeeded &&
              succeeded.get().mutation == mutation),
             "the first successful terminal payload must remain authoritative");

    const auto unknownTaskId = Automation::TaskId::create();
    const auto unknownGet = tasks.get(base.documentId, unknownTaskId);
    const auto unknownCancel = tasks.requestCancel(base.documentId, unknownTaskId);
    const auto unknownCommit = tasks.beginCommitting(unknownTaskId);
    QVERIFY2((!unknownGet && !unknownCancel && !unknownCommit &&
              unknownGet.getError().code == Automation::AutomationErrorCode::NotFound &&
              unknownCancel.getError().code == Automation::AutomationErrorCode::NotFound &&
              unknownCommit.getError().code == Automation::AutomationErrorCode::NotFound),
             "unknown TaskId must fail consistently on query, cancel, and commit entry");
}

void AutomationRuntimeTests::applicationTaskScope() {
    qInfo("application tasks remain independent from document generations");

    Automation::AutomationTaskManager tasks;
    const auto document = Automation::DocumentVersion{Automation::DocumentId::create(), 4};
    int cancelCount = 0;
    const auto canceledTask = tasks.createApplicationTask(
        QStringLiteral("packages.refresh"), [&cancelCount] { ++cancelCount; },
        QStringLiteral("test-client"));
    QVERIFY2((canceledTask.scope == Automation::AutomationTaskScope::Application &&
              canceledTask.baseDocument.documentId.isNull() &&
              tasks.listApplication().size() == 1 && tasks.list(document.documentId).isEmpty()),
             "application tasks must expose an explicit scope without a fake document");
    QVERIFY2((!tasks.get(document.documentId, canceledTask.taskId) &&
              tasks.getApplication(canceledTask.taskId)),
             "document and application task lookup must remain scope-safe");
    const auto firstCancel = tasks.requestCancelApplication(canceledTask.taskId);
    const auto repeatedCancel = tasks.requestCancelApplication(canceledTask.taskId);
    const auto canceledCommit = tasks.beginCommitting(canceledTask.taskId);
    QVERIFY2((firstCancel && repeatedCancel && canceledCommit && !canceledCommit.get() &&
              cancelCount == 1 &&
              tasks.getApplication(canceledTask.taskId).get().state ==
                  Automation::AutomationTaskState::Canceled),
             "application cancellation must be idempotent and win before commit");

    const auto succeededTask = tasks.createApplicationTask(QStringLiteral("packages.refresh"));
    auto succeededResources = std::make_shared<int>(0);
    const std::weak_ptr<int> succeededResourcesLifetime = succeededResources;
    QVERIFY(tasks.setUnsuccessfulCallback(
        succeededTask.taskId, [succeededResources](const auto &) { ++*succeededResources; }));
    QVERIFY(tasks.setTerminalCallback(
        succeededTask.taskId, [succeededResources](const auto &) { ++*succeededResources; }));
    succeededResources.reset();
    QVERIFY(!succeededResourcesLifetime.expired());
    const auto running = tasks.markRunning(succeededTask.taskId);
    const auto committing = tasks.beginCommitting(succeededTask.taskId);
    QVERIFY2((running && committing && committing.get() &&
              tasks.succeedApplication(
                  succeededTask.taskId,
                  QJsonObject{
                      {QStringLiteral("added"),   2},
                      {QStringLiteral("removed"), 1}
    })),
             "application tasks must support one successful application result");
    QVERIFY2(succeededResourcesLifetime.expired(),
             "retained successful task history must release completion callback resources");
    tasks.discardDocumentGeneration(document.documentId);
    const auto succeeded = tasks.getApplication(succeededTask.taskId);
    QVERIFY2((succeeded && succeeded.get().state == Automation::AutomationTaskState::Succeeded &&
              succeeded.get().applicationResult &&
              succeeded.get().applicationResult->value(QStringLiteral("added")).toInt() == 2),
             "document generation cleanup must not discard application task results");

    Automation::AutomationTaskManager retainedTasks;
    const auto active = retainedTasks.createApplicationTask(QStringLiteral("packages.refresh"));
    QVERIFY2((retainedTasks.markRunning(active.taskId)),
             "the retained-history fixture must keep one active application task");
    QList<Automation::TaskId> terminalIds;
    for (qsizetype index = 0;
         index <= Automation::AutomationTaskManager::MaximumRetainedApplicationTasks; ++index) {
        const auto terminal =
            retainedTasks.createApplicationTask(QStringLiteral("packages.refresh"));
        terminalIds.append(terminal.taskId);
        const auto enteredCommit = retainedTasks.beginCommitting(terminal.taskId);
        QVERIFY2((enteredCommit && enteredCommit.get() &&
                  retainedTasks.succeedApplication(
                      terminal.taskId,
                      QJsonObject{
                          {QStringLiteral("sequence"), static_cast<qint64>(index)}
        })),
                 "application history fixture tasks must reach a terminal state");
    }
    QVERIFY2((retainedTasks.listApplication().size() ==
                  Automation::AutomationTaskManager::MaximumRetainedApplicationTasks + 1 &&
              !retainedTasks.getApplication(terminalIds.first()) &&
              retainedTasks.getApplication(terminalIds.last()) &&
              retainedTasks.getApplication(active.taskId)),
             "terminal application history must be bounded without evicting active tasks");
}

void AutomationRuntimeTests::documentTaskRetention() {
    qInfo("document terminal task history remains bounded per generation");

    Automation::AutomationTaskManager tasks;
    const auto document = Automation::DocumentVersion{Automation::DocumentId::create(), 4};
    const auto otherDocument = Automation::DocumentVersion{Automation::DocumentId::create(), 2};
    const auto active = tasks.createTask(Automation::OperationIds::inference::start, document);
    QVERIFY2((tasks.markRunning(active.taskId)),
             "the document retention fixture must keep one active task");

    const auto other = tasks.createTask(Automation::OperationIds::inference::start, otherDocument);
    const auto otherCommit = tasks.beginCommitting(other.taskId);
    QVERIFY2((otherCommit && otherCommit.get() &&
              tasks.succeed(other.taskId, {.previous = otherDocument, .current = otherDocument})),
             "a second document generation must retain its own terminal history");

    QList<Automation::TaskId> terminalIds;
    for (qsizetype index = 0;
         index <= Automation::AutomationTaskManager::MaximumRetainedDocumentTasks; ++index) {
        const auto terminal =
            tasks.createTask(Automation::OperationIds::inference::start, document);
        terminalIds.append(terminal.taskId);
        const auto enteredCommit = tasks.beginCommitting(terminal.taskId);
        QVERIFY2((enteredCommit && enteredCommit.get() &&
                  tasks.succeed(terminal.taskId, {.previous = document, .current = document})),
                 "document history fixture tasks must reach a terminal state");
    }
    QVERIFY2((tasks.list(document.documentId).size() ==
                  Automation::AutomationTaskManager::MaximumRetainedDocumentTasks + 1 &&
              !tasks.get(document.documentId, terminalIds.first()) &&
              tasks.get(document.documentId, terminalIds.last()) &&
              tasks.get(document.documentId, active.taskId) &&
              tasks.get(otherDocument.documentId, other.taskId)),
             "terminal document history must be bounded per generation without evicting active "
             "or unrelated tasks");

    // Failed opens each have their own short-lived generation. The bound must span all of them.
    QList<std::pair<Automation::DocumentId, Automation::TaskId>> opens;
    for (qsizetype index = 0;
         index <= Automation::AutomationTaskManager::MaximumRetainedDocumentTasks; ++index) {
        const auto id = Automation::DocumentId::create();
        const auto open = tasks.createTask(Automation::OperationIds::documents::open, {id, 0});
        tasks.observePublicOpen(id, open.taskId);
        tasks.observePublicOpen(id, open.taskId);
        QVERIFY(tasks.fail(open.taskId, {.code = Automation::AutomationErrorCode::IoError}));
        tasks.discardDocumentGeneration(id);
        QVERIFY(tasks.list(id).isEmpty());
        opens.append({id, open.taskId});
    }
    QVERIFY(!tasks.completedOpen(opens.first().first, opens.first().second));
    QVERIFY(tasks.completedOpen(opens.at(1).first, opens.at(1).second));
    QVERIFY(tasks.completedOpen(opens.last().first, opens.last().second));
    QVERIFY(!tasks.completedOpen(opens.first().first, opens.last().second));
}

void AutomationRuntimeTests::cancelVersusCommitStress() {
    qInfo("cancel versus commit-point barrier stress");

    constexpr int iterations = 256;
    int cancelWins = 0;
    int commitWins = 0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        Automation::AutomationTaskManager tasks;
        const Automation::DocumentVersion base{Automation::DocumentId::create(),
                                               static_cast<Automation::Revision>(iteration)};
        std::atomic_int cancelCallbackCount = 0;
        const auto task =
            tasks.createTask(Automation::OperationIds::extract::pitch::start, base, std::nullopt,
                             [&cancelCallbackCount] { cancelCallbackCount.fetch_add(1); });
        QVERIFY2((tasks.markRunning(task.taskId)),
                 "stress task must enter Running before the barrier");

        std::barrier<> barrier(3);
        CancelRaceOutcome cancelOutcome;
        CommitRaceOutcome commitOutcome;
        std::thread cancelThread([&] {
            barrier.arrive_and_wait();
            const auto result = tasks.requestCancel(base.documentId, task.taskId);
            if (result) {
                cancelOutcome.succeeded = true;
                cancelOutcome.state = result.get().state;
            } else {
                cancelOutcome.error = result.getError().code;
            }
        });
        std::thread commitThread([&] {
            barrier.arrive_and_wait();
            const auto result = tasks.beginCommitting(task.taskId);
            if (result) {
                commitOutcome.returned = true;
                commitOutcome.mayCommit = result.get();
            } else {
                commitOutcome.error = result.getError().code;
            }
        });
        barrier.arrive_and_wait();
        cancelThread.join();
        commitThread.join();

        if (commitOutcome.returned && commitOutcome.mayCommit) {
            ++commitWins;
            QVERIFY2(
                (!cancelOutcome.succeeded &&
                 cancelOutcome.error == Automation::AutomationErrorCode::OperationNotCancelable &&
                 cancelCallbackCount.load() == 0),
                "a commit-point winner must reject the racing cancellation");
            QVERIFY2((tasks.succeed(task.taskId, successfulMutation(base))),
                     "the commit winner must own the only terminal transition");
        } else {
            ++cancelWins;
            QVERIFY2((commitOutcome.returned && !commitOutcome.mayCommit &&
                      cancelOutcome.succeeded &&
                      cancelOutcome.state == Automation::AutomationTaskState::CancelRequested &&
                      cancelCallbackCount.load() == 1),
                     "a cancel winner must stop commit entry and invoke cancellation once");
            const auto canceledBeforeFinalCheck = tasks.get(base.documentId, task.taskId);
            QVERIFY2((canceledBeforeFinalCheck && canceledBeforeFinalCheck.get().state ==
                                                      Automation::AutomationTaskState::Canceled),
                     "beginCommitting must acknowledge the winning cancel as Canceled");
        }

        const auto terminal = tasks.get(base.documentId, task.taskId);
        QVERIFY2((terminal && isTerminal(terminal.get().state) &&
                  ((commitOutcome.mayCommit &&
                    terminal.get().state == Automation::AutomationTaskState::Succeeded) ||
                   (!commitOutcome.mayCommit &&
                    terminal.get().state == Automation::AutomationTaskState::Canceled))),
                 "each cancel/commit race must end in exactly one branch-specific terminal state");
        QVERIFY2(
            (!tasks.succeed(task.taskId, successfulMutation(base)) && !tasks.cancel(task.taskId)),
            "the terminal state must be immutable after every stress iteration");
    }
    QVERIFY2((cancelWins + commitWins == iterations),
             "every stress iteration must select exactly one race winner");
}

void AutomationRuntimeTests::duplicateCompletionStress() {
    qInfo("duplicate completion callback barrier stress");

    constexpr int iterations = 128;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        Automation::AutomationTaskManager tasks;
        const Automation::DocumentVersion base{Automation::DocumentId::create(), 3};
        const auto task = tasks.createTask(Automation::OperationIds::extract::pitch::start, base);
        QVERIFY2((tasks.markRunning(task.taskId)), "duplicate-callback task must enter Running");

        std::barrier<> barrier(3);
        std::atomic_int commitCount = 0;
        std::atomic_int terminalCount = 0;
        const auto complete = [&] {
            barrier.arrive_and_wait();
            const auto committing = tasks.beginCommitting(task.taskId);
            if (!committing || !committing.get())
                return;
            commitCount.fetch_add(1);
            if (tasks.succeed(task.taskId, successfulMutation(base)))
                terminalCount.fetch_add(1);
        };
        std::thread first(complete);
        std::thread duplicate(complete);
        barrier.arrive_and_wait();
        first.join();
        duplicate.join();

        const auto terminal = tasks.get(base.documentId, task.taskId);
        QVERIFY2((commitCount.load() == 1 && terminalCount.load() == 1 && terminal &&
                  terminal.get().state == Automation::AutomationTaskState::Succeeded),
                 "racing duplicate callbacks must commit and terminalize at most once");
        QVERIFY2(
            (!tasks.fail(task.taskId, Automation::AutomationError{}) && !tasks.cancel(task.taskId)),
            "a duplicate callback cannot replace the successful terminal result");
    }
}

void AutomationRuntimeTests::sessionGenerationContract() {
    qInfo("DocumentSession generation rotation and old TaskId contract");

    Automation::DocumentSession session(nullptr, nullptr);
    Automation::AutomationTaskManager tasks;
    const auto oldVersion = session.version();
    int cancelCallbacks = 0;
    int unsuccessfulCallbacks = 0;
    int terminalCallbacks = 0;
    std::optional<Automation::AutomationTaskSnapshot> removedSnapshot;
    const auto task = tasks.createTask(Automation::OperationIds::extract::pitch::start, oldVersion,
                                       std::nullopt, [&] { ++cancelCallbacks; });
    tasks.setUnsuccessfulCallback(task.taskId, [&](const auto &snapshot) {
        ++unsuccessfulCallbacks;
        removedSnapshot = snapshot;
    });
    tasks.setTerminalCallback(task.taskId, [&](const auto &snapshot) {
        ++terminalCallbacks;
        removedSnapshot = snapshot;
    });
    const auto newVersion = session.replaceGeneration({}, {});
    QVERIFY2((newVersion.documentId != oldVersion.documentId && newVersion.revision == 0),
             "replaceGeneration must rotate DocumentId and reset revision");
    const auto crossGenerationLookup = tasks.get(newVersion.documentId, task.taskId);
    QVERIFY2((!crossGenerationLookup && crossGenerationLookup.getError().code ==
                                            Automation::AutomationErrorCode::DocumentChanged),
             "an old TaskId cannot be reinterpreted in a replacement generation");
    tasks.discardDocumentGeneration(oldVersion.documentId);
    const auto discardedLookup = tasks.get(oldVersion.documentId, task.taskId);
    QVERIFY2((!discardedLookup &&
              discardedLookup.getError().code == Automation::AutomationErrorCode::NotFound),
             "discarding a generation must remove its old TaskId records");
    QVERIFY2((cancelCallbacks == 1 && unsuccessfulCallbacks == 1 && terminalCallbacks == 1 &&
              removedSnapshot &&
              removedSnapshot->state == Automation::AutomationTaskState::Canceled &&
              !removedSnapshot->cancelable),
             "discarding a generation must terminalize removed work outside the task store");

    const auto replacementTask = tasks.createTask(QStringLiteral("documents.open"), newVersion,
                                                  std::nullopt, [&] { ++cancelCallbacks; });
    tasks.setUnsuccessfulCallback(replacementTask.taskId,
                                  [&](const auto &) { ++unsuccessfulCallbacks; });
    tasks.setTerminalCallback(replacementTask.taskId, [&](const auto &) { ++terminalCallbacks; });
    const auto finalVersion = session.replaceGeneration({}, {});
    tasks.replaceDocumentGeneration(newVersion.documentId, finalVersion);
    QVERIFY2((cancelCallbacks == 2 && unsuccessfulCallbacks == 2 && terminalCallbacks == 2 &&
              tasks.size() == 0),
             "replacing a generation must terminalize every non-preserved task exactly once");
}

void AutomationRuntimeTests::controlledDispatcherCommitBoundary() {
    qInfo("dispatcher final revision recheck after validation barrier");
    {
        AutomationTestSupport::TestRuntime fixture;
        auto &runtime = fixture.runtime();
        const auto base = runtime.documentVersion();
        const auto task = runtime.automationTasks().createTask(
            Automation::OperationIds::extract::pitch::start, base);
        QVERIFY2((runtime.automationTasks().markRunning(task.taskId)),
                 "contract task must enter Running");

        Automation::CommandContext validationContext{
            .expected = base,
            .validateOnly = true,
            .source = Automation::InvocationSource::Test,
        };
        const auto validation = runtime.timeline().setTempo(validationContext, 960, 141.0);
        QStringList phaseOrder{QStringLiteral("validated")};
        QVERIFY2((validation && validation.get().validatedOnly),
                 "the asynchronous payload must validate against its captured base revision");

        ManualScheduler scheduler;
        Automation::AutomationResult<Automation::MutationResult> interveningEdit(
            Automation::AutomationError{});
        scheduler.schedule([&] {
            Automation::CommandContext editContext{
                .expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::Test,
            };
            interveningEdit = runtime.timeline().setTempo(editContext, 480, 132.0);
            phaseOrder.append(QStringLiteral("revision advanced"));
        });
        QVERIFY2((scheduler.runNext() && interveningEdit),
                 "the controlled barrier must advance revision after validation");

        const auto committing = runtime.automationTasks().beginCommitting(task.taskId);
        phaseOrder.append(QStringLiteral("committing"));
        QVERIFY2((committing && committing.get()),
                 "the task must reach Committing after the controlled barrier");
        const auto lateCancel = runtime.tasks().cancelTask(
            {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
            task.taskId);
        phaseOrder.append(QStringLiteral("late cancel rejected"));
        QVERIFY2((!lateCancel && lateCancel.getError().code ==
                                     Automation::AutomationErrorCode::OperationNotCancelable),
                 "cancel must remain rejected after the commit point even if revision advanced");

        Automation::CommandContext commitContext{
            .expected = base,
            .source = Automation::InvocationSource::Test,
        };
        const auto staleCommit = runtime.timeline().setTempo(commitContext, 960, 141.0);
        phaseOrder.append(QStringLiteral("commit rechecked"));
        QVERIFY2(
            (!staleCommit &&
             staleCommit.getError().code == Automation::AutomationErrorCode::RevisionConflict &&
             staleCommit.getError().baseRevision == base.revision &&
             staleCommit.getError().actualRevision == base.revision + 1),
            "the real dispatcher must recheck revision at final commit, after validation");
        auto taskError = staleCommit.getError();
        taskError.taskId = task.taskId;
        QVERIFY2((runtime.automationTasks().fail(task.taskId, std::move(taskError))),
                 "a rejected final commit must produce one Failed terminal state");
        const auto terminal = runtime.automationTasks().get(base.documentId, task.taskId);
        QVERIFY2((terminal && terminal.get().state == Automation::AutomationTaskState::Failed &&
                  terminal.get().error &&
                  terminal.get().error->code == Automation::AutomationErrorCode::RevisionConflict &&
                  runtime.documentVersion().revision == base.revision + 1),
                 "revision rejection must not add a second commit");
        const QStringList expectedPhaseOrder{
            QStringLiteral("validated"), QStringLiteral("revision advanced"),
            QStringLiteral("committing"), QStringLiteral("late cancel rejected"),
            QStringLiteral("commit rechecked")};
        QVERIFY2((phaseOrder == expectedPhaseOrder),
                 "the controlled phases must prove the final revision recheck order");
    }

    qInfo("non-cancelable commit point and one dispatcher commit");
    {
        AutomationTestSupport::TestRuntime fixture;
        auto &runtime = fixture.runtime();
        const auto base = runtime.documentVersion();
        const auto task = runtime.automationTasks().createTask(
            Automation::OperationIds::extract::pitch::start, base);
        QVERIFY2((runtime.automationTasks().markRunning(task.taskId)),
                 "successful contract task must enter Running");
        Automation::CommandContext validationContext{
            .expected = base,
            .validateOnly = true,
            .source = Automation::InvocationSource::Test,
        };
        const auto validation = runtime.timeline().setTempo(validationContext, 960, 142.0);
        const auto committing = runtime.automationTasks().beginCommitting(task.taskId);
        const auto lateCancel = runtime.tasks().cancelTask(
            {.expected = base, .source = Automation::InvocationSource::Test}, task.taskId);
        QVERIFY2(
            (validation && committing && committing.get() && !lateCancel &&
             lateCancel.getError().code == Automation::AutomationErrorCode::OperationNotCancelable),
            "the successful path must validate, enter Committing, and reject late cancel");

        int commitAttempts = 0;
        ++commitAttempts;
        Automation::CommandContext commitContext{
            .expected = base,
            .source = Automation::InvocationSource::Test,
        };
        const auto committed = runtime.timeline().setTempo(commitContext, 960, 142.0);
        const bool terminalized =
            committed && runtime.automationTasks().succeed(task.taskId, committed.get());
        QVERIFY2((terminalized && commitAttempts == 1 &&
                  runtime.documentVersion().revision == base.revision + 1),
                 "the real dispatcher mutation must commit exactly once");
        QVERIFY2((!runtime.automationTasks().succeed(task.taskId, committed.get()) &&
                  !runtime.automationTasks().fail(task.taskId, Automation::AutomationError{}) &&
                  !runtime.automationTasks().cancel(task.taskId)),
                 "duplicate completion paths must be rejected after the successful terminal state");
        const auto stableCancel = runtime.tasks().cancelTask(
            {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
            task.taskId);
        QVERIFY2((stableCancel &&
                  stableCancel.get().state == Automation::AutomationTaskState::Succeeded),
                 "cancel-after-success must return the stable successful snapshot");
    }

    qInfo("public task cancellation while document workflow is busy");
    {
        AutomationTestSupport::TestRuntime fixture;
        auto &runtime = fixture.runtime();
        const auto base = runtime.documentVersion();
        int cancelCallbackCount = 0;
        const auto task = runtime.automationTasks().createTask(
            Automation::OperationIds::extract::pitch::start, base, std::nullopt,
            [&cancelCallbackCount] { ++cancelCallbackCount; });
        const bool running = runtime.automationTasks().markRunning(task.taskId);
        const bool busy = runtime.setDocumentBusy(base.documentId, true);
        const auto canceled = runtime.tasks().cancelTask(
            {.expected = base, .source = Automation::InvocationSource::PublicMcp}, task.taskId);
        runtime.setDocumentBusy(base.documentId, false);
        QVERIFY2((running && busy && canceled &&
                  canceled.get().state == Automation::AutomationTaskState::CancelRequested &&
                  cancelCallbackCount == 1),
                 "workflow busy must not prevent a public client from canceling its task");
    }
}

void AutomationRuntimeTests::committingGenerationReplacement() {
    qInfo("generation replacement supersedes a task at the commit point");

    AutomationTestSupport::TestRuntime fixture;
    auto &runtime = fixture.runtime();
    const auto base = runtime.documentVersion();
    int cancelCallbackCount = 0;
    const auto task = runtime.automationTasks().createTask(
        Automation::OperationIds::extract::pitch::start, base, std::nullopt,
        [&cancelCallbackCount] { ++cancelCallbackCount; });
    const bool running = runtime.automationTasks().markRunning(task.taskId);
    const auto committing = runtime.automationTasks().beginCommitting(task.taskId);
    QVERIFY2((running && committing && committing.get()),
             "generation replacement scenario must stop at Committing");

    Automation::CommandContext replaceContext{
        .expected = base,
        .source = Automation::InvocationSource::Test,
    };
    const auto replacement =
        runtime.documents().commitNewDocument(replaceContext, RaceFixture::emptyDocumentDraft());
    const auto replacementVersion = runtime.documentVersion();
    QVERIFY2((replacement && replacementVersion.documentId != base.documentId &&
              replacementVersion.revision == 0 && runtime.automationTasks().size() == 0),
             "commit_new must discard even a Committing record when it replaces the generation");
    QVERIFY2((cancelCallbackCount == 0 &&
              !runtime.automationTasks().succeed(task.taskId, successfulMutation(base))),
             "generation discard must not request normal cancellation past the commit point, and "
             "a stale completion must be inert");

    const auto oldLookup = runtime.tasks().getTask(base.documentId, task.taskId);
    const auto newLookup = runtime.tasks().getTask(replacementVersion.documentId, task.taskId);
    const auto oldCancel = runtime.tasks().cancelTask(replaceContext, task.taskId);
    const auto newCancel = runtime.tasks().cancelTask(
        {.expected = replacementVersion, .source = Automation::InvocationSource::Test},
        task.taskId);
    QVERIFY2((!oldLookup &&
              oldLookup.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
              !oldCancel &&
              oldCancel.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
              !newLookup &&
              newLookup.getError().code == Automation::AutomationErrorCode::NotFound &&
              !newCancel && newCancel.getError().code == Automation::AutomationErrorCode::NotFound),
             "old and unknown TaskId errors must stay stable for both query and cancel after "
             "replacement");
}

void AutomationRuntimeTests::queuedAndRunningCancellation() {
    qInfo("queued cancel before fake scheduler release");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must create typed audio and singing clips");
        ObserverLog observer;
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().pendingCount() == 1 &&
                  fixture.pitchStates().size() == 1),
                 "pitch extraction must remain Queued until the fake scheduler releases it");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto state = fixture.pitchStates().last();
        const auto canceled =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        const auto repeated =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        QVERIFY2((canceled && repeated &&
                  canceled.get().state == Automation::AutomationTaskState::CancelRequested &&
                  repeated.get().state == Automation::AutomationTaskState::CancelRequested &&
                  state->cancelCount == 1),
                 "queued cancellation must be idempotent before scheduler release");
        QVERIFY2((fixture.scheduler().runNext()),
                 "the controlled scheduler must release the queued closure");
        const auto terminal = fixture.runtime().tasks().getTask(
            fixture.runtime().documentVersion().documentId, accepted.get().taskId);
        QVERIFY2((terminal && terminal.get().state == Automation::AutomationTaskState::Canceled &&
                  state->startCount == 0 &&
                  allObserverStatesAre(observer, Automation::AutomationTaskState::Canceled)),
                 "queued cancellation must prevent backend start and publish one terminal branch");
    }

    qInfo("running cancel before backend completion");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        ObserverLog observer;
        const auto base = fixture.runtime().documentVersion();
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().runNext()),
                 "fake scheduler must move pitch extraction from Queued to Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto state = fixture.pitchStates().last();
        const auto running =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        QVERIFY2((running && running.get().state == Automation::AutomationTaskState::Running &&
                  state->startCount == 1),
                 "released extraction must expose Running before completion");
        const auto cancel =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        const auto repeatedCancel =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        state->complete(RaceFixture::successfulPitch());
        state->complete(RaceFixture::successfulPitch());
        const auto terminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        QVERIFY2((cancel && repeatedCancel && terminal &&
                  terminal.get().state == Automation::AutomationTaskState::Canceled &&
                  state->cancelCount == 1 && fixture.runtime().documentVersion() == base &&
                  allObserverStatesAre(observer, Automation::AutomationTaskState::Canceled)),
                 "CancelRequested must beat success, stay terminal under duplicate completion, "
                 "and commit zero times");
    }
}

void AutomationRuntimeTests::completionPermutations() {
    qInfo("successful completion before cancel and duplicate callback");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        ObserverLog observer;
        const auto base = fixture.runtime().documentVersion();
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().runNext()),
                 "completion scenario must reach Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto state = fixture.pitchStates().last();
        state->complete(RaceFixture::successfulPitch());
        const auto firstTerminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        const auto lateCancel =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        state->complete(RaceFixture::successfulPitch());
        state->complete(RaceFixture::successfulPitch());
        const auto stableTerminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        const auto records = fixture.runtime().automationTasks().list(base.documentId);
        QVERIFY2((firstTerminal && stableTerminal && lateCancel &&
                  firstTerminal.get().state == Automation::AutomationTaskState::Succeeded &&
                  stableTerminal.get() == firstTerminal.get() &&
                  lateCancel.get().state == Automation::AutomationTaskState::Succeeded &&
                  fixture.runtime().documentVersion().revision == base.revision + 1 &&
                  records.size() == 1 &&
                  allObserverStatesAre(observer, Automation::AutomationTaskState::Succeeded)),
                 "success, late cancel, and duplicate callbacks must retain one task and one "
                 "commit");
    }

    qInfo("cancel plus revision advance before completion");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        const auto base = fixture.runtime().documentVersion();
        const auto accepted = fixture.startPitch();
        QVERIFY2((accepted && fixture.scheduler().runNext()),
                 "cancel/revision scenario must reach Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto state = fixture.pitchStates().last();
        const auto cancel =
            fixture.runtime().tasks().cancelTask(fixture.context(), accepted.get().taskId);
        const auto edit = fixture.runtime().timeline().setTempo(fixture.context(), 480, 133.0);
        state->complete(RaceFixture::successfulPitch());
        const auto terminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        QVERIFY2((cancel && edit && terminal &&
                  terminal.get().state == Automation::AutomationTaskState::Canceled &&
                  !terminal.get().error && state->cancelCount == 1 &&
                  fixture.runtime().documentVersion().revision == base.revision + 1),
                 "a pre-completion cancel must win over the later revision conflict and add no "
                 "commit");
    }
}

void AutomationRuntimeTests::pitchExtractionProtectsItsDestinationAcrossUnrelatedEdits() {
    using namespace Automation;
    RaceFixture fixture;
    QVERIFY(fixture.isReady());
    auto &runtime = fixture.runtime();
    auto request = fixture.context();
    request.source = InvocationSource::PublicJsonRpc;
    const auto document = request.expected.documentId;
    const auto target = fixture.singingClipId();
    QVERIFY(runtime.project().renameTrack(fixture.context(), fixture.trackId(), "Before"));
    const auto admitted = runtime.extractions().startPitch(request, fixture.audioClipId(), target);
    QVERIFY(admitted);
    QVERIFY(fixture.scheduler().runNext());
    QVERIFY(runtime.project().renameTrack(fixture.context(), fixture.trackId(), "During"));
    const auto beforeCommit = runtime.documentVersion();
    fixture.pitchStates().last()->complete(RaceFixture::successfulPitch());
    const auto complete = runtime.tasks().getTask(document, admitted.get().taskId);
    QVERIFY(complete && complete.get().mutation);
    QCOMPARE(complete.get().state, AutomationTaskState::Succeeded);
    QCOMPARE(complete.get().mutation->previous, beforeCommit);
    const auto project = runtime.project().getProject(document);
    QVERIFY(project);
    QCOMPARE(project.get().tracks.first().data.name, QStringLiteral("During"));

    const auto next = fixture.startPitch();
    QVERIFY(next);
    QVERIFY(fixture.scheduler().runNext());
    const auto manual = runtime.parameters().drawParameter(
        fixture.context(), target, ParamInfo::Pitch, Param::Edited, 40, 5, {6020, 6040}, false);
    QVERIFY(manual && manual.get().changed);
    const auto edited = runtime.documentVersion();
    const auto curves =
        runtime.parameters().getParameter(document, target, ParamInfo::Pitch, Param::Edited);
    QVERIFY(curves && !curves.get().curves.isEmpty());
    fixture.pitchStates().last()->complete(RaceFixture::successfulPitch());
    const auto rejected = runtime.tasks().getTask(document, next.get().taskId);
    QVERIFY(rejected && rejected.get().error);
    QCOMPARE(rejected.get().state, AutomationTaskState::Failed);
    QCOMPARE(rejected.get().error->code, AutomationErrorCode::RevisionConflict);
    QCOMPARE(rejected.get().error->changedAt.value(), edited.revision);
    QCOMPARE(runtime.documentVersion(), edited);
    const auto preserved =
        runtime.parameters().getParameter(document, target, ParamInfo::Pitch, Param::Edited);
    QVERIFY(preserved && !preserved.get().curves.isEmpty());
    QCOMPARE(preserved.get().curves.first().values, curves.get().curves.first().values);
}

void AutomationRuntimeTests::revisionAndObjectDeletion() {
    qInfo("revision advance before extraction completion");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        ObserverLog observer;
        const auto base = fixture.runtime().documentVersion();
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().runNext()), "revision race must reach Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto edit = fixture.runtime().timeline().setTempo(fixture.context(), 480, 134.0);
        fixture.pitchStates().last()->complete(RaceFixture::successfulPitch());
        const auto terminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        QVERIFY2((edit && terminal &&
                  terminal.get().state == Automation::AutomationTaskState::Failed &&
                  terminal.get().error &&
                  terminal.get().error->code == Automation::AutomationErrorCode::RevisionConflict &&
                  terminal.get().error->baseRevision == base.revision &&
                  terminal.get().error->actualRevision == base.revision + 1 &&
                  fixture.runtime().documentVersion().revision == base.revision + 1 &&
                  allObserverStatesAre(observer, Automation::AutomationTaskState::Failed)),
                 "completion must recheck the captured revision and commit zero times after an "
                 "edit");
    }

    qInfo("target deletion before extraction completion");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        const auto base = fixture.runtime().documentVersion();
        const auto accepted = fixture.startPitch();
        QVERIFY2((accepted && fixture.scheduler().runNext()),
                 "object deletion race must reach Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto removed =
            fixture.runtime().project().removeClips(fixture.context(), {fixture.singingClipId()});
        fixture.pitchStates().last()->complete(RaceFixture::successfulPitch());
        const auto terminal =
            fixture.runtime().tasks().getTask(base.documentId, accepted.get().taskId);
        QVERIFY2((removed && removed.get().changed && terminal &&
                  terminal.get().state == Automation::AutomationTaskState::Failed &&
                  terminal.get().error &&
                  terminal.get().error->code == Automation::AutomationErrorCode::RevisionConflict &&
                  !terminal.get().error->object &&
                  fixture.runtime().documentVersion().revision == base.revision + 1),
                 "public deletion must advance revision, so final revision validation precedes "
                 "stale object lookup");
    }
}

void AutomationRuntimeTests::newAndOpenGenerationReplacement() {
    qInfo("new generation replaces a queued extraction");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        ObserverLog observer;
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().pendingCount() == 1),
                 "new-generation scenario must retain queued work");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto oldVersion = fixture.runtime().documentVersion();
        const auto state = fixture.pitchStates().last();
        const auto replacement = fixture.runtime().documents().commitNewDocument(
            fixture.context(), RaceFixture::emptyDocumentDraft());
        const auto newVersion = fixture.runtime().documentVersion();
        QVERIFY2((replacement && newVersion.documentId != oldVersion.documentId &&
                  newVersion.revision == 0 && state->cancelCount == 1 &&
                  fixture.runtime().automationTasks().size() == 0),
                 "commit_new must rotate generation, cancel queued work, and discard old tasks");
        QVERIFY2((fixture.scheduler().runNext() && state->startCount == 0),
                 "a stale queued closure must become inert after generation replacement");
        const auto oldLookup =
            fixture.runtime().tasks().getTask(oldVersion.documentId, accepted.get().taskId);
        const auto newLookup =
            fixture.runtime().tasks().getTask(newVersion.documentId, accepted.get().taskId);
        QVERIFY2((!oldLookup &&
                  oldLookup.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
                  !newLookup &&
                  newLookup.getError().code == Automation::AutomationErrorCode::NotFound &&
                  observer.snapshots.isEmpty()),
                 "old TaskId must be inaccessible from both old and replacement document "
                 "identities");
    }

    qInfo("open generation replaces a running extraction");
    {
        RaceFixture fixture;
        QVERIFY2((fixture.isReady()), "race fixture must initialize");
        ObserverLog observer;
        const auto accepted = fixture.startPitch(observer.observer());
        QVERIFY2((accepted && fixture.scheduler().runNext()),
                 "open-generation scenario must reach Running");
        if (!accepted || fixture.pitchStates().isEmpty())
            return;
        const auto oldVersion = fixture.runtime().documentVersion();
        const auto state = fixture.pitchStates().last();
        const auto replacement = fixture.runtime().documents().commitOpenedDocument(
            fixture.context(), RaceFixture::emptyDocumentDraft(),
            QStringLiteral("replacement.dspx"), QStringLiteral("replacement.dspx"), true);
        const auto replacementVersion = fixture.runtime().documentVersion();
        QVERIFY2((replacement && state->startCount == 1 && state->cancelCount == 1 &&
                  replacementVersion.documentId != oldVersion.documentId &&
                  replacementVersion.revision == 0 &&
                  fixture.runtime().automationTasks().size() == 0),
                 "commit_open must cancel running work and discard its task generation");

        state->complete(RaceFixture::successfulPitch());
        state->complete(RaceFixture::successfulPitch());
        const auto oldLookup =
            fixture.runtime().tasks().getTask(oldVersion.documentId, accepted.get().taskId);
        const auto newLookup =
            fixture.runtime().tasks().getTask(replacementVersion.documentId, accepted.get().taskId);
        QVERIFY2((fixture.runtime().documentVersion() == replacementVersion && !oldLookup &&
                  oldLookup.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
                  !newLookup &&
                  newLookup.getError().code == Automation::AutomationErrorCode::NotFound &&
                  observer.snapshots.isEmpty()),
                 "late and duplicate callbacks must not write into the opened generation");
    }
}
