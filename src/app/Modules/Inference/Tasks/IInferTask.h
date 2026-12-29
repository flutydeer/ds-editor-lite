#ifndef IINFERTASK_H
#define IINFERTASK_H

#include <lite/Tasking/Task.h>
#include "Modules/Inference/Models/InferenceTaskContext.h"
#include <lite/Support/Macros.h>
#include "InferTaskCommon.h"

LITE_INTERFACE IInferTask : public Task {
    I_DECL(IInferTask)
    I_NODSCD(int clipId() const);
    I_NODSCD(int pieceId() const);
    I_NODSCD(InferenceTaskContext inferenceContext() const);
    I_NODSCD(bool success() const);

    [[nodiscard]] bool sessionReplaced() const {
        return m_activeInference.sessionReplaced();
    }
    [[nodiscard]] bool waitingForStage() const {
        return m_activeInference.waitingForStage();
    }
    void terminate() override {
        Task::terminate();
        m_activeInference.stop();
    }

protected:
    [[nodiscard]] bool executionInterrupted() const {
        return isTerminateRequested() || sessionReplaced();
    }
    ActiveInference m_activeInference;
};



#endif // IINFERTASK_H
