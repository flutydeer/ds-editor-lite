#include "TempoPopup.h"

TempoPopup::TempoPopup(QObject *parent)
    : TimelineMarkerPopup(TimelineMarkerEditor::Kind::Tempo, parent) {
    setObjectName(QStringLiteral("tempoPopup"));
    connect(m_editor, &TimelineMarkerEditor::tempoEdited, this, &TempoPopup::tempoSelected);
}
