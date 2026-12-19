#include "TimeSignaturePopup.h"

TimeSignaturePopup::TimeSignaturePopup(QObject *parent)
    : TimelineMarkerPopup(TimelineMarkerEditor::Kind::TimeSignature, parent) {
    setObjectName(QStringLiteral("timeSignaturePopup"));
    connect(m_editor, &TimelineMarkerEditor::signatureEdited, this,
            &TimeSignaturePopup::timeSignatureSelected);
}
