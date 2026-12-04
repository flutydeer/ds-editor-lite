#include "TimeSignaturePopupWidget.h"

TimeSignaturePopupWidget::TimeSignaturePopupWidget(QObject *parent)
    : TimelineMarkerPopup(TimelineMarkerEditor::Kind::TimeSignature, parent) {
    setObjectName(QStringLiteral("timeSignaturePopup"));
    connect(m_editor, &TimelineMarkerEditor::signatureEdited, this,
            &TimeSignaturePopupWidget::timeSignatureSelected);
}
