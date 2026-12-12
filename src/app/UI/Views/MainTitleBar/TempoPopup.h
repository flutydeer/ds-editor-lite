#pragma once
#include "UI/Views/Common/TimelineMarkerPopup.h"

class TempoPopup final : public TimelineMarkerPopup {
    Q_OBJECT
public:
    explicit TempoPopup(QObject *parent = nullptr);

    void setTempo(double value) {
        m_editor->setTempo(value);
    }

signals:
    void tempoSelected(double tempo);
};
