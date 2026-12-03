#include "InfoLaneView.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include <QContextMenuEvent>
#include <QMouseEvent>

InfoLaneView::InfoLaneView(InfoLaneItem::Kind kind, QWidget *parent, bool detachable)
    : QQuickWidget(parent),
      m_item(new InfoLaneItem(kind, nullptr, InfoLaneItem::ThemeSource::HostProperties)) {
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    if (detachable)
        m_presentation = new QuickWidgetPresentation(*this, *m_item);
    else
        setContent({}, nullptr, m_item);
    m_widgetBackground = observeQuickWidgetBackground(*this, *m_item, [this](QPointF origin) {
        if (!m_presentation || !m_presentation->isExternal())
            m_item->setRasterOrigin(origin);
    });
    m_item->setBackgroundProvider(m_widgetBackground);
    m_item->setAcceptHoverEvents(false);
    m_item->setLaneFont(font());
    connect(m_item, &InfoLaneItem::wheelHorScale, this, &InfoLaneView::wheelHorScale);
    connect(m_item, &InfoLaneItem::wheelVerScale, this, &InfoLaneView::wheelVerScale);
    connect(m_item, &InfoLaneItem::wheelHorScroll, this, &InfoLaneView::wheelHorScroll);
    connect(m_item, &InfoLaneItem::wheelVerScroll, this, &InfoLaneView::wheelVerScroll);
}

void InfoLaneView::attachQuickPresentation(QQuickItem *slot) {
    if (!m_presentation)
        return;
    m_item->clearHover();
    m_presentation->attach(slot);
    m_item->setAcceptHoverEvents(slot != nullptr);
    m_item->setRasterOrigin(slot ? QPointF() : mapTo(window(), QPointF()));
    m_item->setBackgroundProvider(slot ? std::function<QImage()>() : m_widgetBackground);
}

bool InfoLaneView::event(QEvent *event) {
    if (!m_presentation || !m_presentation->isExternal()) {
        if (event->type() == QEvent::MouseMove)
            m_item->hoverAt(static_cast<QMouseEvent *>(event)->position());
        else if (event->type() == QEvent::Hide || event->type() == QEvent::Leave)
            m_item->clearHover();
    }
    const auto handled = QQuickWidget::event(event);
    if (event->type() == QEvent::FontChange)
        m_item->setLaneFont(font());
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
