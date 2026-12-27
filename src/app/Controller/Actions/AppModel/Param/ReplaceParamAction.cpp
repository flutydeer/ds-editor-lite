#include "ReplaceParamAction.h"

#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>

ReplaceParamAction::ReplaceParamAction(const ParamInfo::Name paramName, const Param::Type paramType,
                                       const QList<Curve *> &curves, SingingClip *clip)
    : m_paramName(paramName), m_paramType(paramType), m_clip(clip) {
    AppModelUtils::copyCurves(curves, m_inactiveCurves);
}

ReplaceParamAction::~ReplaceParamAction() {
    qDeleteAll(m_inactiveCurves);
}

void ReplaceParamAction::swapCurves() {
    const auto param = m_clip->params.getParamByName(m_paramName);
    param->swapCurves(m_paramType, m_inactiveCurves, m_clip);
    m_clip->notifyParamChanged(m_paramName, m_paramType);
}

void ReplaceParamAction::execute() {
    swapCurves();
}

void ReplaceParamAction::undo() {
    swapCurves();
}
