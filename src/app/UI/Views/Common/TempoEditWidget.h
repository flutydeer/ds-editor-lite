#pragma once
#include "TimelineMarkerView.h"

class TempoEditWidget final : public TimelineMarkerView {
    Q_OBJECT
public:
    explicit TempoEditWidget(QWidget *parent = nullptr, std::function<qint64()> nowMs = {});

    void setTempo(double value) {
        m_editor->setTempo(value);
    }

    double tempo() const {
        return m_editor->tempo();
    }

    void resetTapTempo() {
        m_editor->resetTapTempo();
    }

signals:
    void tempoChanged(double tempo);
};
