#pragma once

#include "EditorViewportAnimation.h"

#include <QSizeF>
#include <QTimer>
#include <functional>

// Direct manipulation owns a temporary displacement beyond the scroll range.
// Only the bounded position belongs to the document, scrollbars and navigation.
class ElasticScroll final {
public:
    // A rebound reports zero movement, so it cannot overwrite a position
    // changed independently on the other axis (e.g. by playback).
    using Apply = std::function<void(QPointF movement, QPointF displacement)>;

    explicit ElasticScroll(Apply apply);

    // Positive deltas increase the scroll offset. Return the axes on which
    // inertia has reached a boundary and should stop.
    Qt::Orientations pan(QPointF position, QPointF delta, QPointF maximum, QSizeF viewport,
                         Qt::ScrollPhase phase);

    [[nodiscard]] bool displaced() const {
        return !m_pull.isNull();
    }

    void reset();

private:
    void release();
    void applyPull(QPointF pull, QPointF movement = {});

    Apply m_apply;
    EditorViewportAnimation m_rebound;
    QTimer m_idle;
    QPointF m_pull;
    QSizeF m_limit;
    Qt::Orientations m_stoppedAxes;
};
