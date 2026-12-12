#include "EditTempoDialog.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <utility>

EditTempoDialog::EditTempoDialog(int tick, double tempo, WindowDialogs::Owner parent,
                               std::function<qint64()> now)
    : TimelineMarkerDialog(TimelineMarkerEditor::Kind::Tempo, tr("Tempo"),
                           appModel->getBarBeatTickTime(tick), parent, std::move(now)) {
    m_editor->setTempo(tempo);
}

double EditTempoDialog::tempo() const {
    return m_editor->tempo();
}
