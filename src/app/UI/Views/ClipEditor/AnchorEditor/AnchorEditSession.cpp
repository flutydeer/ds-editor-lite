#include "AnchorEditSession.h"
#include "AnchorEditUtils.h"
#include "Controller/ClipController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <utility>

namespace AnchorEditor {
    bool EditSession::begin(SingingClip *clip, ParamInfo::Name parameter) {
        if (!clip)
            return false;
        if (active())
            return clip == m_clip && parameter == m_parameter;
        if (editSessionManager->hasActiveTransaction())
            return false;
        m_id = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Param, clip->id(), {}, {}, {}, {parameter});
        if (!active())
            return false;
        m_clip = clip;
        m_parameter = parameter;
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
        return true;
    }

    void EditSession::publish(const QList<AnchorCurve *> &curves) const {
        if (!m_clip || clipController->clip() != m_clip.data() ||
            !editSessionManager->hasActiveTransaction() ||
            editSessionManager->activeSession().sessionId != m_id)
            return;
        const auto *parameter = m_clip->params.getParamByName(m_parameter);
        auto edited = replaceAnchors(parameter->curves(Param::Edited), curves);
        clipController->onParamEdited(m_parameter, edited);
        qDeleteAll(edited);
    }

    void EditSession::finish(EditFinishReason reason) {
        if (!active())
            return;
        const auto id = std::exchange(m_id, 0);
        m_clip.clear();
        if (editSessionManager->hasActiveTransaction() &&
            editSessionManager->activeSession().sessionId == id) {
            const auto end = reason == EditFinishReason::Commit ? EditSessionEndReason::Commit
                                                                : EditSessionEndReason::Discard;
            editSessionManager->endTransaction(id, end);
        }
        if (!editSessionManager->hasActiveTransaction())
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
    }
}
