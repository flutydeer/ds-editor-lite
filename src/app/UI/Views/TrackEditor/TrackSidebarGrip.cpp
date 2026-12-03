#include "TrackSidebarGrip.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include <QApplication>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QPainter>

TrackSidebarPreview::TrackSidebarPreview(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    connect(this, &TrackSidebarPreview::snapshotChanged, this, [this] {
        m_image = m_snapshot ? m_snapshot->image() : QImage{};
        update();
    });
    connect(this, &TrackSidebarPreview::backgroundChanged, this, &QQuickItem::update);
}

void TrackSidebarPreview::paint(QPainter *painter) {
    const auto bounds = boundingRect();
    // Paint the row and its background as one surface before applying preview opacity.
    painter->fillRect(bounds, m_background);
    painter->drawImage(bounds, m_image);
}

TrackSidebarGrip::TrackSidebarGrip(QQuickItem *parent) : QQuickItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);
    setKeepMouseGrab(true);
    setKeepTouchGrab(true);
    setCursor(Qt::OpenHandCursor);
}

TrackListModel *TrackSidebarGrip::trackList() const {
    return m_model;
}

void TrackSidebarGrip::setTrackList(TrackListModel *model) {
    if (m_model == model)
        return;
    cancel();
    m_model = model;
}

QWindow *TrackSidebarGrip::previewOwner() {
    return EditorInputSurface(this).renderWindow();
}

void TrackSidebarGrip::press(QPointF position) {
    if (m_nativeDrag)
        return;
    cancel();
    if (!m_model)
        return;
    const auto row = m_model->rowAt(position);
    if (row < 0 || row >= m_model->trackCount())
        return;
    m_row = row;
    m_press = position;
    m_previewOffset = position - m_model->rowRect(row).topLeft();
    m_model->setCurrentRow(row);
}

void TrackSidebarGrip::move(QPointF position, bool touch) {
    if (!m_model || m_row < 0 || m_nativeDrag)
        return;
    if (!m_moving) {
        if ((position - m_press).manhattanLength() < QApplication::startDragDistance())
            return;
        m_moving = true;
        m_model->beginReorder(m_row, m_press);
        if (!m_model || !m_moving)
            return;
        if (!touch && m_model->usesNativeDrag()) {
            const QPointer<TrackSidebarGrip> guard(this);
            m_nativeDrag = true;
            m_model->nativeMouseDrag(m_row, m_press);
            if (!guard)
                return;
            m_nativeDrag = false;
            cancel();
            return;
        }
        m_showingMousePreview = !touch;
    }
    if (m_showingMousePreview && m_model->dragRow() == m_row)
        emit mousePreviewChanged(m_row, parentItem()->mapToGlobal(position - m_previewOffset));
    m_model->moveReorder(position);
}

void TrackSidebarGrip::release(QPointF position) {
    if (m_nativeDrag)
        return;
    if (m_moving && m_model)
        m_model->endReorder(position);
    cancel();
}

void TrackSidebarGrip::cancel() {
    if (m_showingMousePreview) {
        m_showingMousePreview = false;
        emit mousePreviewChanged(-1, {});
    }
    if (m_moving && m_model)
        m_model->cancelReorder();
    m_moving = false;
    m_row = -1;
    m_touchId = -1;
}

void TrackSidebarGrip::mousePressEvent(QMouseEvent *event) {
    press(mapToItem(parentItem(), event->position()));
    event->setAccepted(m_row >= 0);
}

void TrackSidebarGrip::mouseMoveEvent(QMouseEvent *event) {
    move(mapToItem(parentItem(), event->position()), false);
    event->accept();
}

void TrackSidebarGrip::mouseReleaseEvent(QMouseEvent *event) {
    release(mapToItem(parentItem(), event->position()));
    event->accept();
}

void TrackSidebarGrip::mouseUngrabEvent() {
    if (!m_nativeDrag)
        cancel();
}

void TrackSidebarGrip::touchEvent(QTouchEvent *event) {
    if (m_nativeDrag) {
        event->ignore();
        return;
    }
    const auto &points = event->points();
    if (event->type() == QEvent::TouchCancel || points.size() != 1) {
        cancel();
        event->accept();
        return;
    }
    const auto &point = points.first();
    const auto position = mapToItem(parentItem(), point.position());
    if (point.state() == QEventPoint::Pressed) {
        press(position);
        if (m_row >= 0)
            m_touchId = point.id();
    } else if (point.id() == m_touchId) {
        if (point.state() == QEventPoint::Updated)
            move(position, true);
        else if (point.state() == QEventPoint::Released)
            release(position);
    }
    event->accept();
}

void TrackSidebarGrip::touchUngrabEvent() {
    if (!m_nativeDrag)
        cancel();
}
