#include "EditorViewportController.h"
#include "EditorViewportScale.h"

#include "EditorScrollUtils.h"

#include "Global/AppGlobal.h"

#include <algorithm>
#include <cmath>

EditorViewportController::EditorViewportController(QObject *parent)
    : QObject(parent), m_offsetAnimation([this](const QPointF &offset) { applyOffset(offset); }) {
}

void EditorViewportController::setPixelsPerQuarterNote(const double value) {
    if (!std::isfinite(value) || value <= 0.0 || qFuzzyCompare(value, m_pixelsPerQuarterNote))
        return;
    const auto previous = state();
    stopAnimation();
    m_pixelsPerQuarterNote = value;
    restoreState(previous);
}

void EditorViewportController::setContentTickRange(const double startTick, const double endTick) {
    if (!std::isfinite(startTick) || !std::isfinite(endTick) || endTick < startTick)
        return;
    const auto previous = state();
    stopAnimation();
    m_startTick = startTick;
    m_endTick = endTick;
    restoreState(previous);
}

void EditorViewportController::setVerticalContent(const double unitCount, const double unitHeight) {
    if (!std::isfinite(unitCount) || !std::isfinite(unitHeight) || unitCount < 0.0 ||
        unitHeight <= 0.0) {
        return;
    }
    const auto previous = state();
    stopAnimation();
    m_unitCount = unitCount;
    m_unitHeight = unitHeight;
    restoreState(previous);
}

void EditorViewportController::setViewportSize(const QSizeF &size) {
    if (size == m_viewportSize)
        return;
    stopAnimation();
    const auto previousScaleX = m_scaleX;
    const auto previousScaleY = m_scaleY;
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    m_viewportSize = QSizeF(std::max(0.0, size.width()), std::max(0.0, size.height()));
    normalize(true);
    m_offsetX = previousOffset.x();
    m_offsetY = previousOffset.y();
    normalize(false);
    notify(!qFuzzyCompare(previousScaleX, m_scaleX) || !qFuzzyCompare(previousScaleY, m_scaleY));
}

void EditorViewportController::setScaleBounds(const double minX, const double maxX,
                                              const double minY, const double maxY) {
    if (minX <= 0.0 || minY <= 0.0 || maxX < minX || maxY < minY)
        return;
    stopAnimation();
    m_minScaleX = minX;
    m_maxScaleX = maxX;
    m_minScaleY = minY;
    m_maxScaleY = maxY;
    normalize(true);
    notify(true);
}

void EditorViewportController::setEnsureContentFillsViewport(const bool horizontal,
                                                             const bool vertical) {
    stopAnimation();
    m_fillX = horizontal;
    m_fillY = vertical;
    normalize(true);
    notify(true);
}

// The margin stays a fixed number of logical pixels at every zoom level.
void EditorViewportController::setLeftMarginPx(const double px) {
    if (!std::isfinite(px) || px < 0.0 || qFuzzyCompare(px, m_leftMarginPx))
        return;
    stopAnimation();
    m_leftMarginPx = px;
    normalize(false);
    notify(false);
}

EditorViewportController::State EditorViewportController::state() const {
    return {
        .centerTick = (startTick() + endTick()) * 0.5,
        .centerUnit = (topUnit() + bottomUnit()) * 0.5,
        .horizontalScale = m_scaleX,
        .verticalScale = m_scaleY,
    };
}

bool EditorViewportController::restoreState(const State &state) {
    if (!std::isfinite(state.centerTick) || !std::isfinite(state.centerUnit) ||
        !std::isfinite(state.horizontalScale) || !std::isfinite(state.verticalScale) ||
        state.horizontalScale <= 0.0 || state.verticalScale <= 0.0) {
        return false;
    }
    stopAnimation();
    m_scaleX = state.horizontalScale;
    m_scaleY = state.verticalScale;
    normalize(true);
    m_offsetX = tickToSceneX(state.centerTick) - m_viewportSize.width() * 0.5;
    m_offsetY = unitToSceneY(state.centerUnit) - m_viewportSize.height() * 0.5;
    normalize(false);
    notify(true);
    return true;
}

bool EditorViewportController::setScale(const double horizontal, const double vertical,
                                        const QPointF &anchor) {
    if (!std::isfinite(horizontal) || !std::isfinite(vertical) || horizontal <= 0.0 ||
        vertical <= 0.0) {
        return false;
    }
    stopAnimation();
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    const bool horizontalChanged = horizontal != m_scaleX;
    const bool verticalChanged = vertical != m_scaleY;
    const auto anchorTick = sceneXToTick(m_offsetX + anchor.x());
    const auto anchorUnit = sceneYToUnit(m_offsetY + anchor.y());
    m_scaleX = horizontal;
    m_scaleY = vertical;
    normalize(true);
    m_offsetX = tickToSceneX(anchorTick) - anchor.x();
    m_offsetY = unitToSceneY(anchorUnit) - anchor.y();
    normalize(false);
    // A vertical-only zoom must leave the horizontal camera exactly alone,
    // including a fractional offset owned by automatic scrolling. Likewise a
    // horizontal-only zoom must not quantize a fractional vertical offset.
    if (!horizontalChanged)
        m_offsetX = previousOffset.x();
    if (!verticalChanged)
        m_offsetY = previousOffset.y();
    notify(true);
    return true;
}

bool EditorViewportController::centerAt(const double tick, const double unit, const bool animated) {
    if (!std::isfinite(tick) || !std::isfinite(unit))
        return false;
    auto target = QPointF(tickToSceneX(tick) - m_viewportSize.width() * 0.5,
                          unitToSceneY(unit) - m_viewportSize.height() * 0.5);
    target.setX(
        EditorScrollUtils::boundedOffset(target.x(), contentWidth(), m_viewportSize.width()));
    target.setY(
        EditorScrollUtils::boundedOffset(target.y(), contentHeight(), m_viewportSize.height()));
    m_offsetAnimation.moveTo({m_offsetX, m_offsetY}, target, animated);
    return true;
}

bool EditorViewportController::ensureVisible(const QRectF &rect, const double xMargin,
                                             const double yMargin, const bool animated) {
    const auto bounds = rect.normalized();
    if (!bounds.isValid() || !std::isfinite(bounds.left()) || !std::isfinite(bounds.top()) ||
        !std::isfinite(bounds.right()) || !std::isfinite(bounds.bottom()) ||
        !std::isfinite(xMargin) || !std::isfinite(yMargin)) {
        return false;
    }

    const auto currentOffset = QPointF(m_offsetX, m_offsetY);
    const auto logicalOffset = m_offsetAnimation.logicalOffset(currentOffset);
    auto target =
        QPointF(EditorScrollUtils::ensureVisibleOffset(logicalOffset.x(), m_viewportSize.width(),
                                                       bounds.left(), bounds.right(), xMargin),
                EditorScrollUtils::ensureVisibleOffset(logicalOffset.y(), m_viewportSize.height(),
                                                       bounds.top(), bounds.bottom(), yMargin));
    target.setX(
        EditorScrollUtils::boundedOffset(target.x(), contentWidth(), m_viewportSize.width()));
    target.setY(
        EditorScrollUtils::boundedOffset(target.y(), contentHeight(), m_viewportSize.height()));
    m_offsetAnimation.moveTo(currentOffset, target, animated);
    return true;
}

bool EditorViewportController::setStartTick(const double tick) {
    if (!std::isfinite(tick))
        return false;
    stopAnimation();
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    m_offsetX = tickToSceneX(tick);
    normalize(false);
    if (QPointF(m_offsetX, m_offsetY) != previousOffset)
        notify(false);
    return true;
}

bool EditorViewportController::setOffset(const QPointF &offset, const bool animated) {
    if (!std::isfinite(offset.x()) || !std::isfinite(offset.y()))
        return false;

    auto target = offset;
    const bool keepOffsetX = target.x() == m_offsetX;
    const bool keepOffsetY = target.y() == m_offsetY;
    target.setX(
        EditorScrollUtils::boundedOffset(target.x(), contentWidth(), m_viewportSize.width()));
    target.setY(
        EditorScrollUtils::boundedOffset(target.y(), contentHeight(), m_viewportSize.height()));
    if (keepOffsetX)
        target.setX(m_offsetX);
    if (keepOffsetY)
        target.setY(m_offsetY);
    m_offsetAnimation.moveTo({m_offsetX, m_offsetY}, target, animated);
    return true;
}

bool EditorViewportController::setStartTickPrecise(const double tick) {
    if (!std::isfinite(tick))
        return false;
    stopAnimation();
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    m_offsetX = std::clamp(tickToSceneX(tick), 0.0, maximumOffset(Qt::Orientation::Horizontal));
    if (QPointF(m_offsetX, m_offsetY) != previousOffset)
        notify(false, true);
    return true;
}

bool EditorViewportController::setOffsetPrecise(const QPointF &offset) {
    if (!std::isfinite(offset.x()) || !std::isfinite(offset.y()))
        return false;
    stopAnimation();
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    m_offsetX = std::clamp(offset.x(), 0.0, maximumOffset(Qt::Orientation::Horizontal));
    m_offsetY = std::clamp(offset.y(), 0.0, maximumOffset(Qt::Orientation::Vertical));
    if (QPointF(m_offsetX, m_offsetY) != previousOffset)
        notify(false, true);
    return true;
}

void EditorViewportController::scrollBy(const QPointF &deltaPixels) {
    setOffset(QPointF(m_offsetX, m_offsetY) + deltaPixels);
}

double EditorViewportController::horizontalScale() const {
    return m_scaleX;
}

double EditorViewportController::verticalScale() const {
    return m_scaleY;
}

double EditorViewportController::startTick() const {
    return sceneXToTick(m_offsetX);
}

double EditorViewportController::endTick() const {
    return sceneXToTick(m_offsetX + m_viewportSize.width());
}

double EditorViewportController::topUnit() const {
    return sceneYToUnit(m_offsetY);
}

double EditorViewportController::bottomUnit() const {
    return sceneYToUnit(m_offsetY + m_viewportSize.height());
}

double EditorViewportController::horizontalOffset() const {
    return m_offsetX;
}

double EditorViewportController::verticalOffset() const {
    return m_offsetY;
}

QPointF EditorViewportController::offset() const {
    return {m_offsetX, m_offsetY};
}

double EditorViewportController::maximumOffset(const Qt::Orientation orientation) const {
    return orientation == Qt::Horizontal
               ? EditorScrollUtils::rangeMaximum(contentWidth(), m_viewportSize.width())
               : EditorScrollUtils::rangeMaximum(contentHeight(), m_viewportSize.height());
}

double EditorViewportController::boundedScale(const Qt::Orientation orientation,
                                              const double requested) const {
    return orientation == Qt::Horizontal
               ? EditorViewportScale::bounded(requested, m_scaleX, effectiveMinimumScaleX(),
                                              m_maxScaleX)
               : EditorViewportScale::bounded(requested, m_scaleY, effectiveMinimumScaleY(),
                                              m_maxScaleY);
}

QRectF EditorViewportController::visibleSceneRect() const {
    return {QPointF(m_offsetX, m_offsetY), m_viewportSize};
}

QRectF EditorViewportController::logicalVisibleSceneRect() const {
    return {m_offsetAnimation.logicalOffset({m_offsetX, m_offsetY}), m_viewportSize};
}

QSizeF EditorViewportController::viewportSize() const {
    return m_viewportSize;
}

double EditorViewportController::tickToSceneX(const double tick) const {
    return (tick - m_startTick) * pixelsPerTick() + m_leftMarginPx;
}

double EditorViewportController::sceneXToTick(const double x) const {
    return m_startTick + (x - m_leftMarginPx) / std::max(0.000001, pixelsPerTick());
}

double EditorViewportController::unitToSceneY(const double unit) const {
    return unit * m_unitHeight * m_scaleY;
}

double EditorViewportController::sceneYToUnit(const double y) const {
    return y / std::max(0.000001, m_unitHeight * m_scaleY);
}

QPointF EditorViewportController::viewportToScene(const QPointF &position) const {
    return position + QPointF(m_offsetX, m_offsetY);
}

void EditorViewportController::normalize(const bool scaleChanged) {
    Q_UNUSED(scaleChanged);
    m_scaleX = std::clamp(m_scaleX, effectiveMinimumScaleX(), m_maxScaleX);
    m_scaleY = std::clamp(m_scaleY, effectiveMinimumScaleY(), m_maxScaleY);
    m_offsetX = EditorScrollUtils::boundedOffset(m_offsetX, contentWidth(), m_viewportSize.width());
    m_offsetY =
        EditorScrollUtils::boundedOffset(m_offsetY, contentHeight(), m_viewportSize.height());
}

void EditorViewportController::applyOffset(const QPointF &offset) {
    const auto previousOffset = QPointF(m_offsetX, m_offsetY);
    m_offsetX =
        std::clamp(offset.x(), 0.0, maximumOffset(Qt::Orientation::Horizontal));
    m_offsetY = std::clamp(offset.y(), 0.0, maximumOffset(Qt::Orientation::Vertical));
    if (QPointF(m_offsetX, m_offsetY) != previousOffset)
        notify(false);
}

void EditorViewportController::stopAnimation() {
    m_offsetAnimation.stop();
}

quint64 EditorViewportController::horizontalRevision() const {
    return m_horizontalRevision;
}

bool EditorViewportController::isOffsetAnimationRunning() const {
    return m_offsetAnimation.isRunning();
}

void EditorViewportController::notify(const bool emitScaleChanged,
                                      const bool automaticHorizontalWrite) {
    const bool horizontalChanged =
        m_pixelsPerQuarterNote != m_notifiedPixelsPerQuarterNote ||
        m_startTick != m_notifiedStartTick || m_endTick != m_notifiedEndTick ||
        m_leftMarginPx != m_notifiedLeftMarginPx ||
        m_viewportSize.width() != m_notifiedViewportWidth || m_scaleX != m_notifiedScaleX ||
        m_offsetX != m_notifiedOffsetX;
    if (horizontalChanged) {
        if (!automaticHorizontalWrite)
            ++m_horizontalRevision;
        m_notifiedPixelsPerQuarterNote = m_pixelsPerQuarterNote;
        m_notifiedStartTick = m_startTick;
        m_notifiedEndTick = m_endTick;
        m_notifiedLeftMarginPx = m_leftMarginPx;
        m_notifiedViewportWidth = m_viewportSize.width();
        m_notifiedScaleX = m_scaleX;
        m_notifiedOffsetX = m_offsetX;
    }
    if (emitScaleChanged)
        emit scaleChanged(m_scaleX, m_scaleY);
    emit timeRangeChanged(startTick(), endTick());
    emit verticalRangeChanged(topUnit(), bottomUnit());
    emit scrollChanged(m_offsetX, m_offsetY);
    emit viewportChanged();
}

double EditorViewportController::effectiveMinimumScaleX() const {
    const auto unscaledWidth = (m_endTick - m_startTick) * m_pixelsPerQuarterNote /
                               static_cast<double>(AppGlobal::ticksPerQuarterNote);
    return EditorViewportScale::effectiveMinimum(m_fillX, m_viewportSize.width(), unscaledWidth,
                                                 m_minScaleX, m_maxScaleX);
}

double EditorViewportController::effectiveMinimumScaleY() const {
    return EditorViewportScale::effectiveMinimum(m_fillY, m_viewportSize.height(),
                                                 m_unitCount * m_unitHeight, m_minScaleY,
                                                 m_maxScaleY);
}

double EditorViewportController::contentWidth() const {
    return std::max(0.0, (m_endTick - m_startTick) * pixelsPerTick()) + m_leftMarginPx;
}

double EditorViewportController::contentHeight() const {
    return std::max(0.0, m_unitCount * m_unitHeight * m_scaleY);
}

double EditorViewportController::pixelsPerTick() const {
    return m_pixelsPerQuarterNote * m_scaleX / AppGlobal::ticksPerQuarterNote;
}
