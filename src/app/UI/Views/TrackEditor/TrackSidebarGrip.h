#pragma once

#include "TrackListModel.h"
#include <QQuickItem>
#include <QPointer>
#include <QWindow>

class TrackSidebarGrip : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(TrackListModel *trackList READ trackList WRITE setTrackList)
public:
    explicit TrackSidebarGrip(QQuickItem *parent = nullptr);
    TrackListModel *trackList() const;
    void setTrackList(TrackListModel *model);
    Q_INVOKABLE QWindow *previewOwner();

signals:
    void mousePreviewChanged(int row, QPointF globalOrigin);

private:
    void press(QPointF position);
    void move(QPointF position, bool touch);
    void release(QPointF position);
    void cancel();
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    QPointer<TrackListModel> m_model;
    int m_row = -1;
    int m_touchId = -1;
    QPointF m_press;
    QPointF m_previewOffset;
    bool m_moving = false;
    bool m_nativeDrag = false;
    bool m_showingMousePreview = false;
};
