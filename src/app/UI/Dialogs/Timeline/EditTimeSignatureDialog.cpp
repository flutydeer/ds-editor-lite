#include "EditTimeSignatureDialog.h"

EditTimeSignatureDialog::EditTimeSignatureDialog(int barIndex, int numerator, int denominator,
                                                 WindowDialogs::Owner parent)
    : TimelineMarkerDialog(TimelineMarkerEditor::Kind::TimeSignature, tr("Time Signature"),
                           tr("Bar %1").arg(barIndex + 1), parent) {
    m_editor->setSignature(numerator, denominator);
}

int EditTimeSignatureDialog::numerator() const {
    return m_editor->numerator();
}

int EditTimeSignatureDialog::denominator() const {
    return m_editor->denominator();
}
