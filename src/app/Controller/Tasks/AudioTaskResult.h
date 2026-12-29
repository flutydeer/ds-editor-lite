#pragma once

#include "Automation/CoreRuntime.h"

// A completed worker can release its file and decoder while its result waits for the model.
struct AudioTaskResult {
    template <typename Worker>
    explicit AudioTaskResult(const Worker &worker)
        : version(worker.documentVersion), id(worker.automationTaskId), clipId(worker.clipId),
          asset(worker.assetSnapshot), canceled(worker.terminated()),
          exception(worker.exceptionMessage()) {
    }

    Automation::DocumentVersion version;
    Automation::TaskId id;
    int clipId;
    Automation::AudioAssetSnapshotDto asset;
    bool canceled;
    QString exception;

    bool available(Automation::CoreRuntime &runtime,
                   const Automation::OperationId &operation) const {
        auto &tasks = runtime.automationTasks();
        if (canceled || tasks.isCancellationRequested(id)) {
            tasks.cancel(id);
            return false;
        }
        if (!exception.isEmpty()) {
            tasks.fail(id, {.code = Automation::AutomationErrorCode::InternalError,
                            .message = exception,
                            .operationId = operation});
            return false;
        }
        return true;
    }

    // A missing file is a failed job even when writing the Missing state succeeded.
    template <typename Apply>
    bool commit(Automation::CoreRuntime &runtime, Apply apply,
                std::optional<Automation::AutomationError> failure = {}) const {
        auto &tasks = runtime.automationTasks();
        const auto context = runtime.derivedWritebackContext(version, true);
        if (!context) {
            tasks.fail(id, context.getError());
            return false;
        }
        auto command = context.get();
        const auto validated = apply(command);
        if (!validated) {
            tasks.fail(id, validated.getError());
            return false;
        }
        const auto committing = tasks.beginCommitting(id);
        if (!committing || !committing.get())
            return false;
        command.validateOnly = false;
        const auto result = apply(command);
        if (!result) {
            tasks.fail(id, result.getError());
            return false;
        }
        if (failure)
            tasks.fail(id, *failure);
        else
            tasks.succeed(id, result.get());
        return true;
    }
};
