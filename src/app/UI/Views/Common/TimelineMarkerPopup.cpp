#include "TimelineMarkerPopup.h"

TimelineMarkerPopup::TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QObject *owner)
    : TransportPopupWindow(owner), m_editor(new TimelineMarkerEditor(kind, this)) {
}

bool TimelineMarkerPopup::ensureForm() {
    return ensureFormLoaded(QUrl(QStringLiteral("qrc:/ui/TimelineMarkerForm.qml")),
                            {
                                {"editor", QVariant::fromValue(m_editor)},
                                {"popup",  true                         }
    });
}

void TimelineMarkerPopup::showAt(const QPoint &globalPos) {
    if (m_editor->isTempo())
        m_editor->resetTapTempo();
    if (ensureForm())
        showFormAt(globalPos);
}
