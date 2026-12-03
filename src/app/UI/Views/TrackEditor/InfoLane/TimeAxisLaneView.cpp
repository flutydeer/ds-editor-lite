#include "TimeAxisLaneView.h"

TimeAxisLaneView::TimeAxisLaneView(QWidget *parent, bool detachable)
    : InfoLaneView(InfoLaneItem::Kind::Seconds, parent, detachable) {
    setObjectName(QStringLiteral("timeAxisLaneView"));
}

QList<TimeAxisLaneView::Division> TimeAxisLaneView::divisionsInView() const {
    return m_item->divisionsInView(width());
}
