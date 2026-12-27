#ifndef DS_EDITOR_LITE_INFERDURATIONSTATE_H
#define DS_EDITOR_LITE_INFERDURATIONSTATE_H

#include "BaseInferState.h"

class InferDurationState : public BaseInferState {
    Q_OBJECT

public:
    explicit InferDurationState(InferPipeline &pipeline, QState *parent = nullptr);
    ~InferDurationState() override = default;

private:
    bool resetState() override;
    IInferTask *createTask() override;
    void addTaskToController(IInferTask *task) override;
    void cancelTaskInController(int taskId) override;
    bool finishTaskInController(IInferTask *task) override;
    void setTaskResultToPipeline(IInferTask *task) override;
    QString getStateNamePrefix() const override;
    bool validateTaskResult(IInferTask *task, SingingClip *clip) override;
};

#endif // DS_EDITOR_LITE_INFERDURATIONSTATE_H
