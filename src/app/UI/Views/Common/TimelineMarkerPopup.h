#pragma once

#include "TimelineMarkerEditor.h"
#include "TransportPopupWindow.h"

class TimelineMarkerPopup : public TransportPopupWindow {
    Q_OBJECT
public:
    TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QObject *owner);
    void showAt(const QPoint &globalPos);

protected:
    bool ensureForm() override;
    TimelineMarkerEditor *const m_editor;
};
