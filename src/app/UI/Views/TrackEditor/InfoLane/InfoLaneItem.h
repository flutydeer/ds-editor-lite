#pragma once

#include "UI/Utils/ITimelinePainter.h"
#include "UI/Views/Common/EditorTouchGesture.h"
#include <lite/Core/SingletonRegistry.h>

#include <QColor>
#include <QFont>
#include <QImage>
#include <QQuickItem>

class InfoLaneItem final : public QQuickItem, public ITimelinePainter {
    Q_OBJECT
public:
    enum class Kind { Header, Seconds, Tempo, TimeSignature };

    struct Division {
        double milliseconds = 0;
        double x = 0;
        bool withTenths = true;
        bool labeled = false;
    };

    explicit InfoLaneItem(Kind kind, QQuickItem *parent = nullptr);

    void setTimeRange(double startTick, double endTick);
    void setTimeline(const Timeline &timeline);
    void setQuantize(int quantize) override;
    void setTitle(const QString &title);
    void setTitleMargins(int left, int right);
    void setLaneFont(const QFont &font);
    void syncRasterPhase();

    [[nodiscard]] QList<Division> divisionsInView(qreal laneWidth) const;
    void hoverAt(const QPointF &position);
    void clearHover();
    void requestContextMenu(const QPointF &local, const QPoint &global);

signals:
    void editRequested(int location);
    void markerMenuRequested(int location, const QPoint &global);
    void wheelHorScale(QWheelEvent *event);
    void wheelVerScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void wheelVerScroll(QWheelEvent *event);

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *data) override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    bool event(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct Chip {
        int id;
        int tick;
        QString text;
        int textWidth;
    };

    void refresh();
    void applyTheme();
    void rebuildChips();
    void updateTitleSize();
    [[nodiscard]] double tickToX(double tick) const;
    [[nodiscard]] double xToTick(double x) const;
    [[nodiscard]] QRectF chipRect(int index) const;
    [[nodiscard]] int chipIndexAt(const QPointF &point) const;
    [[nodiscard]] int editLocation(const QPointF &point) const;
    void paintSeconds(QPainter &painter) const;
    void paintChips(QPainter &painter);
    void paintSurface(QPainter &painter);
    void drawBar(QPainter *painter, int tick, int bar) override;
    void drawBeat(QPainter *painter, int tick, int bar, int beat) override;
    void drawSubdivision(QPainter *painter, int tick, int level, int levelCount) override;

    const Kind m_kind;
    const SingletonRegistry::Context m_document;
    double m_startTick = 0, m_endTick = 0;
    double m_position = 0, m_lastPosition = 0;
    int m_hoveredChip = -1;
    EditorTouchGesture m_touch;
    QList<Chip> m_chips;
    QString m_title;
    int m_titleLeft = 12, m_titleRight = 4;
    QFont m_font;
    QImage m_snapshot;
    QPointF m_phase, m_textureOffset;
    QColor m_backdrop, m_separatorColor;
    QColor m_textColor{200, 201, 204};
    QColor m_minorTextColor{160, 160, 160};
    QColor m_markerColor{200, 201, 204};
    QColor m_hoverFillColor{255, 255, 255, 26};
    QColor m_barLineColor{8, 9, 10};
    QColor m_beatLineColor{22, 25, 28};
    QColor m_commonLineColor{28, 32, 36};
    QColor m_playheadColor{200, 200, 200};
    QColor m_lastPlayheadColor{160, 160, 160};
};
