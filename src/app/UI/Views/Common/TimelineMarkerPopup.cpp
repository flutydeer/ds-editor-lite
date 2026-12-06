#include "TimelineMarkerPopup.h"
#include <lite/Support/SystemUtils.h>

TimelineMarkerPopup::TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QObject *owner)
    : TransportPopupWindow(owner), m_editor(new TimelineMarkerEditor(kind, this)) {
}

void TimelineMarkerPopup::showAt(const QPoint &globalPos) {
    if (m_editor->isTempo())
        m_editor->resetTapTempo();
    showFormAt(globalPos, QUrl(QStringLiteral("qrc:/ui/TimelineMarkerForm.qml")),
               {{"editor", QVariant::fromValue(m_editor)}, {"popup", true},
                {"nativeBorder", SystemUtils::isWindows11()}});
}
