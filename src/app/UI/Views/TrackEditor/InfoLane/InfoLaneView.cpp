#include "InfoLaneView.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include <QContextMenuEvent>
#include <QMouseEvent>

InfoLaneView::InfoLaneView(InfoLaneItem::Kind kind, QWidget *parent)
    : QQuickWidget(parent),
      m_item(new InfoLaneItem(kind, nullptr, InfoLaneItem::ThemeSource::HostProperties)) {
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setContent({}, nullptr, m_item);
    observeQuickWidgetOrigin(*this, *m_item,
                             [this](QPointF origin) { m_item->setRasterOrigin(origin); });
    m_item->setAcceptHoverEvents(false);
    m_item->setLaneFont(font());
    connect(m_item, &InfoLaneItem::wheelHorScale, this, &InfoLaneView::wheelHorScale);
    connect(m_item, &InfoLaneItem::wheelVerScale, this, &InfoLaneView::wheelVerScale);
    connect(m_item, &InfoLaneItem::wheelHorScroll, this, &InfoLaneView::wheelHorScroll);
    connect(m_item, &InfoLaneItem::wheelVerScroll, this, &InfoLaneView::wheelVerScroll);
}

bool InfoLaneView::event(QEvent *event) {
    if (event->type() == QEvent::MouseMove)
        m_item->hoverAt(static_cast<QMouseEvent *>(event)->position());
    else if (event->type() == QEvent::Hide || event->type() == QEvent::Leave)
        m_item->clearHover();
    const auto handled = QQuickWidget::event(event);
    if (event->type() == QEvent::FontChange)
        m_item->setLaneFont(font());
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::Polish ||
        event->type() == QEvent::StyleChange)
        m_item->setBackdropColor(palette().color(QPalette::Window));
    return handled;
}

void InfoLaneView::contextMenuEvent(QContextMenuEvent *event) {
    m_item->requestContextMenu(event->pos(), event->globalPos());
    event->accept();
}

void InfoLaneView::setTimeRange(double startTick, double endTick) {
    m_item->setTimeRange(startTick, endTick);
}

void InfoLaneView::setPixelsPerQuarterNote(int pixels) {
    m_item->setPixelsPerQuarterNote(pixels);
}

void InfoLaneView::setQuantize(int quantize) {
    m_item->setQuantize(quantize);
}

void InfoLaneView::setTimeline(const Timeline &timeline) {
    m_item->setTimeline(timeline);
}
