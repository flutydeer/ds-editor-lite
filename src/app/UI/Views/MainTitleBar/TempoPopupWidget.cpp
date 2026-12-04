#include "TempoPopupWidget.h"

TempoPopupWidget::TempoPopupWidget(QObject *parent)
    : TimelineMarkerPopup(TimelineMarkerEditor::Kind::Tempo, parent) {
    setObjectName(QStringLiteral("tempoPopup"));
    connect(m_editor, &TimelineMarkerEditor::tempoEdited, this, &TempoPopupWidget::tempoSelected);
}
