#ifndef INFOLANEVIEW_H
#define INFOLANEVIEW_H

#include "InfoLaneItem.h"
#include <QQuickWidget>

class QuickWidgetPresentation;

// Connects a Quick timeline lane to the current editor layout and its theme.
class InfoLaneView : public QQuickWidget {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_item, QColor textColor READ textColor WRITE setTextColor)
    Q_PRIVATE_PROPERTY(m_item, QColor markerColor READ markerColor WRITE setMarkerColor)
    Q_PRIVATE_PROPERTY(m_item, QColor hoverFillColor READ hoverFillColor WRITE setHoverFillColor)
    Q_PRIVATE_PROPERTY(m_item, QColor barLineColor READ barLineColor WRITE setBarLineColor)
    Q_PRIVATE_PROPERTY(m_item, QColor beatLineColor READ beatLineColor WRITE setBeatLineColor)
    Q_PRIVATE_PROPERTY(m_item, QColor commonLineColor READ commonLineColor WRITE setCommonLineColor)
    Q_PRIVATE_PROPERTY(m_item, QColor playheadColor READ playheadColor WRITE setPlayheadColor)
    Q_PRIVATE_PROPERTY(m_item,
                       QColor lastPlayheadColor READ lastPlayheadColor WRITE setLastPlayheadColor)

public:
    void attachQuickPresentation(QQuickItem *slot);
    void setPixelsPerQuarterNote(int pixels);
    void setQuantize(int quantize);
    void setTimeline(const Timeline &timeline);

public slots:
    void setTimeRange(double startTick, double endTick);

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelVerScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void wheelVerScroll(QWheelEvent *event);

protected:
    explicit InfoLaneView(InfoLaneItem::Kind kind, QWidget *parent, bool detachable = false);
    bool event(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    InfoLaneItem *const m_item;

private:
    QuickWidgetPresentation *m_presentation = nullptr;
    std::function<QImage()> m_widgetBackground;
};

#endif // INFOLANEVIEW_H
