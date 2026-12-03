#ifndef TIMELINEVIEW_H
#define TIMELINEVIEW_H

#include "TimelineItem.h"

#include <QQuickWidget>

class QuickWidgetPresentation;

// Adapts the ruler to editor layouts and their QSS theme properties.
class TimelineView : public QQuickWidget {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_item, QColor playheadColor READ playheadColor WRITE setPlayheadColor)
    Q_PRIVATE_PROPERTY(m_item, QColor barScaleColor READ barScaleColor WRITE setBarScaleColor)
    Q_PRIVATE_PROPERTY(m_item, QColor barTickColor READ barTickColor WRITE setBarTickColor)
    Q_PRIVATE_PROPERTY(m_item, QColor beatScaleColor READ beatScaleColor WRITE setBeatScaleColor)
    Q_PRIVATE_PROPERTY(m_item, QColor beatTickColor READ beatTickColor WRITE setBeatTickColor)
    Q_PRIVATE_PROPERTY(
        m_item, QColor subdivisionFromColor READ subdivisionFromColor WRITE setSubdivisionFromColor)
    Q_PRIVATE_PROPERTY(
        m_item, QColor subdivisionToColor READ subdivisionToColor WRITE setSubdivisionToColor)
    Q_PRIVATE_PROPERTY(m_item, QColor loopMarkerColor READ loopMarkerColor WRITE setLoopMarkerColor)
    Q_PRIVATE_PROPERTY(m_item, QColor loopMarkerDisabledColor READ loopMarkerDisabledColor WRITE
                                   setLoopMarkerDisabledColor)
    Q_PRIVATE_PROPERTY(m_item,
                       QColor piecePendingColor READ piecePendingColor WRITE setPiecePendingColor)
    Q_PRIVATE_PROPERTY(m_item,
                       QColor pieceRunningColor READ pieceRunningColor WRITE setPieceRunningColor)
    Q_PRIVATE_PROPERTY(m_item, QColor pieceRunningColorHigh READ pieceRunningColorHigh WRITE
                                   setPieceRunningColorHigh)
    Q_PRIVATE_PROPERTY(m_item,
                       QColor pieceSuccessColor READ pieceSuccessColor WRITE setPieceSuccessColor)
    Q_PRIVATE_PROPERTY(m_item,
                       QColor pieceFailedColor READ pieceFailedColor WRITE setPieceFailedColor)

public:
    explicit TimelineView(QWidget *parent = nullptr, bool detachable = false);
    void setCanEditLoop(bool canEdit);
    void setPixelsPerQuarterNote(int pixels);
    void attachQuickPresentation(QQuickItem *slot);

public slots:
    void setTimeRange(double startTick, double endTick);
    void setPosition(double tick);
    void setQuantize(int quantize);
    void setDataContext(SingingClip *clip);

signals:
    void wheelHorScale(QWheelEvent *event);
    void setLastPositionTriggered(double tick);

private:
    TimelineItem *const m_item;
    QuickWidgetPresentation *m_presentation = nullptr;
    std::function<QImage()> m_widgetBackground;
};

#endif // TIMELINEVIEW_H
