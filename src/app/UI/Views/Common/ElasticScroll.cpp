#include "ElasticScroll.h"

#include <lite/Support/ObjectContext.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    // A pull starts at half speed and progressively stiffens. Cap the stored
    // travel too, so even a very long drag can be reversed with a short stroke.
    double resisted(double pull, double limit) {
        return limit > 0 ? limit * pull / (2.0 * limit + std::abs(pull)) : 0.0;
    }

    double pullLimit(double extent) {
        return std::clamp(extent * 0.3, 0.0, 120.0);
    }
}

ElasticScroll::ElasticScroll(Apply apply)
    : m_apply(std::move(apply)), m_rebound([this](QPointF pull) { applyPull(pull); }) {
    m_idle.setSingleShot(true);
    m_idle.setInterval(100);
    ObjectContext::connect(&m_idle, &QTimer::timeout, &m_idle, [this] { release(); });
}

Qt::Orientations ElasticScroll::pan(QPointF position, QPointF delta, QPointF maximum,
                                    QSizeF viewport, Qt::ScrollPhase phase) {
    if (!std::isfinite(delta.x()) || !std::isfinite(delta.y())) {
        release();
        return Qt::Horizontal | Qt::Vertical;
    }
    m_idle.stop();
    const bool momentum = phase == Qt::ScrollMomentum;
    if (!momentum && phase != Qt::ScrollEnd) {
        m_rebound.stop();
        m_stoppedAxes = {};
    }
    m_limit = {pullLimit(viewport.width()), pullLimit(viewport.height())};
    const auto advance = [&](Qt::Orientation axis, double &offset, double &pull, double step,
                             double end, double limit) {
        if (end <= 0 || limit <= 0) {
            offset = pull = 0;
            m_stoppedAxes |= axis;
            return;
        }
        if (momentum && (m_stoppedAxes.testFlag(axis) || pull != 0.0))
            return;
        const double requested = offset + pull + step;
        offset = std::clamp(requested, 0.0, end);
        pull = std::clamp(requested - offset, -3 * limit, 3 * limit);
    };
    const auto previous = position;
    auto pull = m_pull;
    advance(Qt::Horizontal, position.rx(), pull.rx(), delta.x(), maximum.x(), m_limit.width());
    advance(Qt::Vertical, position.ry(), pull.ry(), delta.y(), maximum.y(), m_limit.height());
    if (pull != m_pull)
        m_rebound.stop();
    applyPull(pull, position - previous);
    if (momentum || phase == Qt::ScrollEnd)
        release();
    else if (phase == Qt::NoScrollPhase && !m_pull.isNull())
        m_idle.start();
    return m_stoppedAxes;
}

void ElasticScroll::applyPull(QPointF pull, QPointF movement) {
    m_pull = pull;
    m_apply(movement, {resisted(pull.x(), m_limit.width()), resisted(pull.y(), m_limit.height())});
}

void ElasticScroll::release() {
    if (m_pull.isNull())
        return;
    // Momentum is absorbed once per axis. The other axis may still glide.
    if (m_pull.x() != 0)
        m_stoppedAxes |= Qt::Horizontal;
    if (m_pull.y() != 0)
        m_stoppedAxes |= Qt::Vertical;
    m_rebound.moveTo(m_pull, {}, true);
}

void ElasticScroll::reset() {
    m_idle.stop();
    m_rebound.stop();
    m_stoppedAxes = {};
    m_pull = {};
}
