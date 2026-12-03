#include "TimeSignaturePopupWidget.h"

TimeSignaturePopupWidget::TimeSignaturePopupWidget(QWidget *parent)
    : TimelineMarkerPopup(TimelineMarkerEditor::Kind::TimeSignature, parent) {
    setObjectName(QStringLiteral("timeSignaturePopup"));
    connect(m_editor, &TimelineMarkerEditor::signatureEdited, this,
            &TimeSignaturePopupWidget::timeSignatureSelected);
}
