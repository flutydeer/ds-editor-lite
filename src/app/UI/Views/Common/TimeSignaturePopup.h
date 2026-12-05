#pragma once
#include "TimelineMarkerPopup.h"

class TimeSignaturePopup final : public TimelineMarkerPopup {
    Q_OBJECT
public:
    explicit TimeSignaturePopup(QObject *parent = nullptr);

    void setTimeSignature(int numerator, int denominator) {
        m_editor->setSignature(numerator, denominator);
    }

signals:
    void timeSignatureSelected(int numerator, int denominator);
};
