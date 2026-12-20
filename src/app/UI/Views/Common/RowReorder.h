#pragma once

#include "EdgeAutoScroller.h"

#include <QSharedPointer>
#include <QUrl>

class QAbstractItemModel;
class QQuickItem;
class QQuickItemGrabResult;

// Rounding each boundary avoids cumulative drift at fractional zoom.
struct ListRowGeometry {
    Q_GADGET
public:
    qreal extent = 1;

    Q_INVOKABLE int top(int row) const {
        return qRound(row * extent);
    }

    Q_INVOKABLE int height(int row) const {
        return top(row + 1) - top(row);
    }

    int rowAt(qreal y) const;
};

class RowReorder final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QRectF viewport READ viewport WRITE setViewport NOTIFY viewportChanged)
    Q_PROPERTY(int sourceRow READ sourceRow NOTIFY sourceChanged)
    Q_PROPERTY(qreal boundaryY READ boundaryY NOTIFY boundaryChanged)
    Q_PROPERTY(QPointF previewOrigin READ previewOrigin NOTIFY positionChanged)
    Q_PROPERTY(QUrl previewUrl READ previewUrl NOTIFY previewChanged)

public:
    enum class DropArea { Rows, RowsAndTrailingSpace };
    RowReorder(QAbstractItemModel &model, DropArea area, EdgeAutoScrollConfig scroll = {});
    ~RowReorder() override;

    QRectF viewport() const {
        return m_viewport;
    }

    void setViewport(const QRectF &viewport);

    int sourceRow() const {
        return m_source;
    }

    qreal boundaryY() const;

    QPointF previewOrigin() const {
        return m_pointer - m_hotSpot;
    }

    QUrl previewUrl() const;

    Q_INVOKABLE void begin(QPointF press, qreal rowHeight, QQuickItem *preview);
    Q_INVOKABLE void move(QPointF position);
    Q_INVOKABLE void finish(QPointF position);
    Q_INVOKABLE void cancel();

signals:
    void viewportChanged();
    void sourceChanged();
    void positionChanged();
    void boundaryChanged();
    void previewChanged();
    void scrollRequested(qreal offset);
    void moveRequested(int source, int insertion);

private:
    int insertionAt(QPointF position) const;
    void updateBoundary();

    QAbstractItemModel &m_model;
    const DropArea m_area;
    EdgeAutoScroller m_scroll;
    ListRowGeometry m_rows;
    QRectF m_viewport;
    QPointF m_pointer;
    QPointF m_hotSpot;
    int m_source = -1;
    int m_insertion = -1;
    QSharedPointer<QQuickItemGrabResult> m_preview;
};
