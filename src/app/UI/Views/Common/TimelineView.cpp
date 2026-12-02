#include "TimelineView.h"

#include "UI/Utils/QuickWidgetOrigin.h"

TimelineView::TimelineView(QWidget *parent)
    : QQuickWidget(parent),
      m_item(new TimelineItem(nullptr, TimelineItem::ThemeSource::HostProperties)) {
    setObjectName("TimelineView");
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setContent({}, nullptr, m_item);
    m_item->setBackgroundProvider(observeQuickWidgetBackground(
        *this, *m_item, [item = m_item](QPointF origin) { item->setRasterOrigin(origin); }));
    connect(m_item, &TimelineItem::setLastPositionTriggered, this,
            &TimelineView::setLastPositionTriggered);
    connect(m_item, &TimelineItem::wheelHorScale, this, &TimelineView::wheelHorScale);
}

void TimelineView::setCanEditLoop(bool canEdit) {
    m_item->setCanEditLoop(canEdit);
}

void TimelineView::setPixelsPerQuarterNote(int pixels) {
    m_item->setPixelsPerQuarterNote(pixels);
}

void TimelineView::setTimeRange(double startTick, double endTick) {
    m_item->setTimeRange(startTick, endTick);
}

void TimelineView::setPosition(double tick) {
    m_item->setPlaybackPosition(tick);
}

void TimelineView::setQuantize(int quantize) {
    m_item->setQuantize(quantize);
}

void TimelineView::setDataContext(SingingClip *clip) {
    m_item->setDataContext(clip);
}
