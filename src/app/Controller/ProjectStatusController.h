#ifndef PROJECTSTATUSCONTROLLER_H
#define PROJECTSTATUSCONTROLLER_H

#include "ModelChangeHandler.h"
#include <lite/Core/Singleton.h>

class ProjectStatusController final : public ModelChangeHandler {
    Q_OBJECT

private:
    explicit ProjectStatusController() = default;
    ~ProjectStatusController() override = default;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(ProjectStatusController)
    Q_DISABLE_COPY_MOVE(ProjectStatusController)

private:
    void handleTempoChanged() override;
    void handleStructureChanged(const Clip *changedClip) override;
    void handleClipRemoved(Clip *clip) override;
    void handleClipPropertyChanged(Clip *clip) override;
    static void updateProjectEditableLength();
};



#endif // PROJECTSTATUSCONTROLLER_H
