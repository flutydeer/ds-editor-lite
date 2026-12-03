#pragma once
#include "TimelineMarkerView.h"

class TimeSignatureEditWidget final : public TimelineMarkerView {
    Q_OBJECT
public:
    explicit TimeSignatureEditWidget(QWidget *parent = nullptr);

    void setTimeSignature(int numerator, int denominator) {
        m_editor->setSignature(numerator, denominator);
    }

    int numerator() const {
        return m_editor->numerator();
    }

    int denominator() const {
        return m_editor->denominator();
    }

signals:
    void timeSignatureEdited(int numerator, int denominator);
};
