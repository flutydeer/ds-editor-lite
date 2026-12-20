#ifndef TIMELINEITEM_H
#define TIMELINEITEM_H

#include "UI/Quick/PixelAlignment.h"
#include <QTimer>
#include <QElapsedTimer>
#include <QMap>
#include <QImage>
#include <QPointer>
#include <functional>

#include <lite/Core/SingletonRegistry.h>
#include <lite/ProjectModel/AppModel/LoopSettings.h>
#include <lite/ProjectModel/InferenceData/InferStatus.h>
#include "UI/Utils/ITimelinePainter.h"

class SingingClip;
class InferPiece;

class TimelineItem : public PixelAlignedItem, public ITimelinePainter {
    Q_OBJECT

public:
    explicit TimelineItem(QQuickItem *parent = nullptr);
    ~TimelineItem() override;

    void setCanEditLoop(bool canEdit);
    void setTimeRange(double startTick, double endTick);
    void setPlaybackPosition(double tick);
    void setBackgroundProvider(std::function<QImage()> provider);
    void setQuantize(int quantize) override;
    void setDataContext(SingingClip *clip);

signals:
    void wheelHorScale(QWheelEvent *event);
    void setLastPositionTriggered(double tick);

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;

private:
    enum LoopDragMode { None, DragStart, DragEnd, DragBody };

    struct PieceColorTransition {
        QColor fromColor;
        qint64 startTime;
        static constexpr int duration = 200;
    };

    void requestRuler();
    void applyTheme();
    void onPiecesChanged(const QList<InferPiece *> &pieces);
    void updatePulseTimer();
    QColor runningColor(qint64 elapsedMs) const;
    void startTransition(InferPiece *piece, InferStatus oldStatus);
    void drawBar(QPainter *painter, int tick, int bar) override;
    void drawBeat(QPainter *painter, int tick, int bar, int beat) override;
    void drawSubdivision(QPainter *painter, int tick, int level, int levelCount) override;
    void drawPieces(QPainter *painter) const;
    void drawPieceDebugOverlay(QPainter *painter, const InferPiece *piece) const;
    void drawPiece(QPainter *painter, const InferPiece *piece) const;
    void drawLoopBackground(QPainter *painter) const;
    void drawLoopMarkers(QPainter *painter) const;
    double tickToX(double tick) const;
    double xToTick(double x) const;
    void updateCursor(const QPoint &pos);
    LoopDragMode hitTestLoop(const QPoint &pos) const;
    void cancelLoopDrag();

    const SingletonRegistry::Context m_context;
    QImage m_ruler;
    std::function<QImage()> m_background;
    QPointF m_devicePhase;
    QPointF m_textureOffset;
    double m_startTick = 0;
    double m_endTick = 0;
    double m_position = 0;
    QPointer<SingingClip> m_clip;
    QList<QMetaObject::Connection> m_pieceConnections;
    QList<QColor> m_piecesColors = {QColor(100, 100, 100), QColor(95, 99, 108),
                                    QColor(155, 255, 174), QColor(255, 155, 157)};
    QColor m_runningColorHigh = {154, 158, 168};
    QColor m_playheadColor = {200, 200, 200};
    QColor m_barTickColor = {92, 96, 100};
    QColor m_beatScaleColor = {160, 160, 160};
    QColor m_beatTickColor = {72, 75, 78};
    QColor m_subdivisionFromColor = {76, 79, 83};
    QColor m_subdivisionToColor = {57, 59, 61};
    QColor m_loopMarkerColor = {155, 186, 255};
    QColor m_loopMarkerDisabledColor = {57, 59, 61};

    static constexpr int m_textPaddingLeft = 2;
    static constexpr int m_loopRegionHeight = 10;
    static constexpr int m_loopHandleWidth = 8;
    bool m_canEditLoop = false;
    LoopDragMode m_loopDragMode = None;
    LoopSettings m_originalLoop;
    int m_loopDragStartPos = 0;
    QTimer m_pieceUpdateThrottle;
    QTimer m_pulseTimer;
    QElapsedTimer m_pulseElapsed;
    QMap<int, PieceColorTransition> m_transitions;
    QMap<int, InferStatus> m_previousStatus;
};

#endif // TIMELINEITEM_H
