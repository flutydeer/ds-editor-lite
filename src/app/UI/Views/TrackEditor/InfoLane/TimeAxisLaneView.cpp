#include "TimeAxisLaneView.h"

TimeAxisLaneView::TimeAxisLaneView(QWidget *parent)
    : InfoLaneView(InfoLaneItem::Kind::Seconds, parent) {
    setObjectName(QStringLiteral("timeAxisLaneView"));
}

QList<TimeAxisLaneView::Division> TimeAxisLaneView::divisionsInView() const {
    return m_item->divisionsInView(width());
}
