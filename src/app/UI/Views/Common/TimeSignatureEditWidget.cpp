#include "TimeSignatureEditWidget.h"

TimeSignatureEditWidget::TimeSignatureEditWidget(QWidget *parent)
    : TimelineMarkerView(TimelineMarkerEditor::Kind::TimeSignature, parent) {
    connect(m_editor, &TimelineMarkerEditor::signatureEdited, this,
            &TimeSignatureEditWidget::timeSignatureEdited);
}
