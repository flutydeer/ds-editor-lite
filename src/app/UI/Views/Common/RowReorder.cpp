#include "RowReorder.h"

#include <QAbstractItemModel>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QStyleHints>

#include <algorithm>
#include <cmath>

int ListRowGeometry::rowAt(qreal y) const {
    if (y < 0 || !std::isfinite(y))
        return -1;
    const int row = int(std::floor(y / extent));
    if (y < top(row))
        return row - 1;
    return y >= top(row + 1) ? row + 1 : row;
}

RowReorder::RowReorder(QAbstractItemModel &model, DropArea area, EdgeAutoScrollConfig scroll)
    : m_model(model), m_area(area) {
    m_scroll.setConfig(scroll);
    connect(&model, &QAbstractItemModel::rowsAboutToBeInserted, this, &RowReorder::cancel);
    connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this, &RowReorder::cancel);
    connect(&model, &QAbstractItemModel::rowsAboutToBeMoved, this, &RowReorder::cancel);
    connect(&model, &QAbstractItemModel::modelAboutToBeReset, this, &RowReorder::cancel);
    connect(&model, &QAbstractItemModel::layoutAboutToBeChanged, this, &RowReorder::cancel);
    connect(&m_scroll, &EdgeAutoScroller::frame, this, [this](double dt) {
        const auto step = m_scroll.computeDragStep(m_pointer, QRectF({}, m_viewport.size()), dt);
        if (step.y())
            emit scrollRequested(m_viewport.top() + step.y());
    });
}

RowReorder::~RowReorder() = default;

void RowReorder::setViewport(const QRectF &viewport) {
    if (viewport == m_viewport)
        return;
    m_viewport = viewport;
    emit viewportChanged();
    if (m_source >= 0)
        updateBoundary();
}

qreal RowReorder::boundaryY() const {
    return m_insertion < 0 ? -1 : std::max(0., m_rows.top(m_insertion) - m_viewport.top());
}

QUrl RowReorder::previewUrl() const {
    return m_preview && !m_preview->image().isNull() ? m_preview->url() : QUrl{};
}

void RowReorder::begin(QPointF press, qreal rowHeight, QQuickItem *preview) {
    cancel();
    if (!std::isfinite(rowHeight) || rowHeight < 1)
        return;
    m_rows.extent = rowHeight;
    const auto y = press.y() + m_viewport.top();
    const int row = m_rows.rowAt(y);
    if (row < 0 || row >= m_model.rowCount())
        return;
    m_source = row;
    m_pointer = press;
    m_hotSpot = {press.x(), y - m_rows.top(row)};
    m_scroll.prepareDrag(press, Qt::Vertical);
    if (preview) {
        m_preview = preview->grabToImage();
        if (m_preview)
            connect(m_preview.data(), &QQuickItemGrabResult::ready, this,
                    &RowReorder::previewChanged);
    }
    emit sourceChanged();
    emit positionChanged();
}

int RowReorder::insertionAt(QPointF position) const {
    if (m_source < 0 || !QRectF({}, m_viewport.size()).contains(position))
        return -1;
    const auto y = position.y() + m_viewport.top();
    const int row = m_rows.rowAt(y);
    const int count = m_model.rowCount();
    if (row < 0 || (row >= count && m_area == DropArea::Rows))
        return -1;
    const int slot = row >= count ? count : row + (y >= m_rows.top(row) + m_rows.height(row) / 2.);
    return slot == m_source || slot == m_source + 1 ? -1 : slot;
}

void RowReorder::updateBoundary() {
    m_insertion = insertionAt(m_pointer);
    emit boundaryChanged();
}

void RowReorder::move(QPointF position) {
    if (m_source < 0)
        return;
    m_pointer = position;
    const QRectF bounds({}, m_viewport.size());
    if (bounds.contains(position)) {
        if (!m_scroll.isDragArmed())
            m_scroll.prepareDrag(position, Qt::Vertical);
        m_scroll.updateDragState(position, bounds,
                                 QGuiApplication::styleHints()->startDragDistance());
    } else {
        m_scroll.stopDrag();
    }
    emit positionChanged();
    updateBoundary();
}

void RowReorder::finish(QPointF position) {
    const int from = m_source;
    const int to = insertionAt(position);
    cancel();
    if (to >= 0)
        emit moveRequested(from, to);
}

void RowReorder::cancel() {
    if (m_source < 0)
        return;
    m_scroll.stopDrag();
    m_source = -1;
    m_insertion = -1;
    m_preview.reset();
    emit sourceChanged();
    emit boundaryChanged();
    emit previewChanged();
}
