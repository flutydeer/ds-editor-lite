#include "TempoEditWidget.h"

TempoEditWidget::TempoEditWidget(QWidget *parent, std::function<qint64()> nowMs)
    : TimelineMarkerView(TimelineMarkerEditor::Kind::Tempo, parent, std::move(nowMs)) {
    connect(m_editor, &TimelineMarkerEditor::tempoEdited, this, &TempoEditWidget::tempoChanged);
}
