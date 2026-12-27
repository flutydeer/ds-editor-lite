#ifndef REPLACEPARAMACTION_H
#define REPLACEPARAMACTION_H

#include <lite/ProjectModel/AppModel/Params.h>
#include <lite/History/IAction.h>

class SingingClip;

class ReplaceParamAction final : public IAction {
public:
    explicit ReplaceParamAction(ParamInfo::Name paramName, Param::Type paramType,
                                const QList<Curve *> &curves, SingingClip *clip);
    ~ReplaceParamAction() override;
    Q_DISABLE_COPY_MOVE(ReplaceParamAction)
    void execute() override;
    void undo() override;

private:
    void swapCurves();
    ParamInfo::Name m_paramName = ParamInfo::Unknown;
    Param::Type m_paramType = Param::Type::Unknown;
    QList<Curve *> m_inactiveCurves;
    SingingClip *m_clip = nullptr;
};



#endif // REPLACEPARAMACTION_H
