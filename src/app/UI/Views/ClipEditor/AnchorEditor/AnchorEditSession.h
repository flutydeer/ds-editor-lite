#pragma once

#include "AnchorEditController.h"
#include <lite/ProjectModel/AppModel/Params.h>
#include <QPointer>

class SingingClip;

namespace AnchorEditor {
    class EditSession {
    public:
        bool begin(SingingClip *clip, ParamInfo::Name parameter);
        void publish(const QList<AnchorCurve *> &curves) const;
        void finish(EditFinishReason reason);
        bool active() const { return m_id != 0; }

    private:
        quint64 m_id = 0;
        QPointer<SingingClip> m_clip;
        ParamInfo::Name m_parameter = ParamInfo::Unknown;
    };
}
