#include "ParamCurveLayer.h"

#include "UI/Views/ClipEditor/CurveRenderUtils.h"
#include "UI/Utils/OverlappingHandleResolver.h"
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "UI/Utils/AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>
#include <lite/Support/MathUtils.h>

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

ParamCurveLayer::ParamCurveLayer(const ParamProperties &properties) : m_properties(&properties) {
}

void ParamCurveLayer::setGeometry(const QRectF &viewport, double pixelsPerTick,
                                  double sceneHeight) {
    if (m_viewport == viewport && m_pixelsPerTick == pixelsPerTick && m_sceneHeight == sceneHeight)
        return;
    m_viewport = viewport;
    m_pixelsPerTick = pixelsPerTick;
    m_sceneHeight = sceneHeight;
    invalidateCurves();
}

ParamCurveLayer::~ParamCurveLayer() {
    qDeleteAll(m_drawCurvesEditedBak);
    qDeleteAll(m_anchorCurvesEdited);
    qDeleteAll(m_drawCurvesEdited);
    qDeleteAll(m_drawCurvesOriginal);
}

void ParamCurveLayer::setParamProperties(const ParamProperties &properties) {
    cancelCurveTransform(true);
    clearParams();
    m_properties = &properties;
    m_curveTransformConfig.properties = m_properties;
}

void ParamCurveLayer::loadOriginal(const QList<DrawCurve *> &curves) {
    // Own commits make the transform idle before their synchronous model update. A transform that
    // is still active here was interrupted by an external reload and must close its transaction.
    cancelCurveTransform(true);
    AppModelUtils::copyCurves(curves, m_drawCurvesOriginal);
    reloadCurveTransformSource();
    invalidateCurves();
}

void ParamCurveLayer::loadEdited(const QList<DrawCurve *> &curves) {
    cancelCurveTransform(true);
    AppModelUtils::copyCurves(curves, m_drawCurvesEdited);
    reloadCurveTransformSource();
    invalidateCurves();
}

void ParamCurveLayer::loadAnchorEdited(const QList<AnchorCurve *> &curves) {
    qDeleteAll(m_anchorCurvesEdited);
    m_anchorCurvesEdited.clear();
    for (const auto *curve : curves) {
        if (curve) {
            if (auto *sampled = curve->toDrawCurve())
                m_anchorCurvesEdited.append(sampled);
        }
    }
    invalidateCurves();
}

void ParamCurveLayer::clearParams() {
    cancelCurveTransform(true);
    for (const auto curve : m_drawCurvesOriginal)
        delete curve;
    for (const auto curve : m_drawCurvesEdited)
        delete curve;
    for (const auto curve : m_anchorCurvesEdited)
        delete curve;
    m_drawCurvesOriginal.clear();
    m_drawCurvesEdited.clear();
    m_anchorCurvesEdited.clear();
    m_curveTransform.clear();
    invalidateCurves();
}

void ParamCurveLayer::cancelEdit() {
    if (cancelEditState())
        invalidateCurves();
}

void ParamCurveLayer::setEraseMode(const bool on) {
    m_eraseMode = on;
    if (on)
        m_traceMode = false;
    invalidateCurves();
}

void ParamCurveLayer::setTraceMode(const bool on) {
    m_traceMode = on;
    if (on)
        m_eraseMode = false;
    invalidateCurves();
}

void ParamCurveLayer::setCurveTransformMode(
    const std::optional<CurveTransform::Kind> kind, std::function<double(int)> tickToMilliseconds,
    QList<CurveTransform::Interval> partitions,
    std::function<std::optional<double>(int)> pitchBaselineAtTick) {
    cancelCurveTransform(true);
    m_curveTransformKind = kind;
    m_curveTransformConfig = {};
    if (kind) {
        m_curveTransformConfig.kind = *kind;
        m_curveTransformConfig.properties = m_properties;
        m_curveTransformConfig.tickToMilliseconds = std::move(tickToMilliseconds);
        m_curveTransformConfig.partitions = std::move(partitions);
        m_curveTransformConfig.pitchBaselineAtTick = std::move(pitchBaselineAtTick);
        reloadCurveTransformSource();
    } else {
        m_curveTransform.clear();
    }
    applyCurveCursor(std::nullopt);
    invalidateCurves();
}

void ParamCurveLayer::setBaseCurveVisible(const bool visible) {
    if (m_baseCurveVisible == visible)
        return;
    m_baseCurveVisible = visible;
    invalidateCurves();
}

const QList<DrawCurve *> &ParamCurveLayer::editedCurves() const {
    return m_drawCurvesEdited;
}

double ParamCurveLayer::sceneYForValue(const double value) const {
    return valueToSceneY(value);
}

double ParamCurveLayer::valueAtSceneY(const double y) const {
    return sceneYToValue(y);
}

std::pair<double, double> ParamCurveLayer::valueViewport() const {
    return {m_properties->valueFromNormalized(m_valueViewportMinimum),
            m_properties->valueFromNormalized(m_valueViewportMaximum)};
}

std::pair<double, double> ParamCurveLayer::normalizedValueViewport() const {
    return {m_valueViewportMinimum, m_valueViewportMaximum};
}

bool ParamCurveLayer::setValueViewport(const double minimum, const double maximum) {
    if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum >= maximum ||
        minimum < m_properties->minimum || maximum > m_properties->maximum) {
        return false;
    }
    return setNormalizedValueViewport(m_properties->valueToNormalized(qRound(minimum)),
                                      m_properties->valueToNormalized(qRound(maximum)));
}

bool ParamCurveLayer::setNormalizedValueViewport(const double minimum, const double maximum) {
    if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum < 0.0 || maximum > 1.0 ||
        minimum >= maximum) {
        return false;
    }
    if (qFuzzyCompare(m_valueViewportMinimum, minimum) &&
        qFuzzyCompare(m_valueViewportMaximum, maximum)) {
        return true;
    }
    m_valueViewportMinimum = minimum;
    m_valueViewportMaximum = maximum;
    invalidateCurves();
    return true;
}

const QList<DrawCurve *> &ParamCurveLayer::originalCurves() const {
    return m_drawCurvesOriginal;
}

QColor ParamCurveLayer::graduateColor() const {
    return m_graduateColor;
}

void ParamCurveLayer::setGraduateColor(const QColor &color) {
    if (m_graduateColor == color)
        return;
    m_graduateColor = color;
    invalidateCurves();
}

QColor ParamCurveLayer::originalCurveColor() const {
    return m_originalCurveColor;
}

void ParamCurveLayer::setOriginalCurveColor(const QColor &color) {
    if (m_originalCurveColor == color)
        return;
    m_originalCurveColor = color;
    invalidateCurves();
}

QColor ParamCurveLayer::editedCurveColor() const {
    return m_editedCurveColor;
}

void ParamCurveLayer::setEditedCurveColor(const QColor &color) {
    if (m_editedCurveColor == color)
        return;
    m_editedCurveColor = color;
    invalidateCurves();
}

QColor ParamCurveLayer::backgroundLayerColor() const {
    return m_backgroundLayerColor;
}

void ParamCurveLayer::setBackgroundLayerColor(const QColor &color) {
    if (m_backgroundLayerColor == color)
        return;
    m_backgroundLayerColor = color;
    invalidateCurves();
}

bool ParamCurveLayer::useTrackColorForEditedCurve() const {
    return m_useTrackColorForEditedCurve;
}

void ParamCurveLayer::setUseTrackColorForEditedCurve(const bool on) {
    if (m_useTrackColorForEditedCurve == on)
        return;
    m_useTrackColorForEditedCurve = on;
    invalidateCurves();
}

QColor ParamCurveLayer::resolvedEditedCurveColor() const {
    if (!m_useTrackColorForEditedCurve)
        return m_editedCurveColor;
    return AppColorPalette::instance()->paramLine(curveTrackColorIndex());
}

void ParamCurveLayer::discardAction() {
    if (m_curveTransformKind && m_curveTransform.phase() != CurveTransform::Phase::Idle) {
        cancelCurveTransform(true);
        return;
    }
    if (!cancelEditState()) {
        return;
    }
    notifyEdit(EditNotification::Discarded);
    invalidateCurves();
}

void ParamCurveLayer::commitAction() {
    if (m_curveTransformKind) {
        // Curve transforms own their three-stage release lifecycle. The containing piano-roll
        // view commits its generic action before forwarding the release to the graphics scene.
        // Ending the transform here would discard selection and boundary adjustment prematurely.
        return;
    }
    if (m_mouseMoved) {
        qDebug() << "Edit completed";
        publishEdit(editedCurves());
    }

    m_drawStroke = {};
    m_traceSource.clear();
    m_editType = StrokeMode::None;
    m_mouseMoved = false;
    cancelRequested = false;
    for (const auto curve : m_drawCurvesEditedBak)
        delete curve;
    m_drawCurvesEditedBak.clear();
    m_mouseDown = false;
    m_mouseDownButton = Qt::NoButton;
    invalidateCurves();
    notifyEdit(EditNotification::Committed);
}

double ParamCurveLayer::valueToSceneY(const double value) const {
    const auto yMin = paddingTopBottom;
    const auto yMax = m_sceneHeight - paddingTopBottom;
    const auto availableHeight = yMax - yMin;
    const auto finiteValue = std::isfinite(value) ? value : m_properties->defaultValue;
    const auto clippedValue =
        MathUtils::clip(finiteValue, m_properties->minimum, m_properties->maximum);
    const auto normalizedValue = m_properties->valueToNormalized(clippedValue);
    const auto viewportSpan = m_valueViewportMaximum - m_valueViewportMinimum;
    const auto viewportValue = (normalizedValue - m_valueViewportMinimum) / viewportSpan;
    return (1 - viewportValue) * availableHeight + yMin;
}

double ParamCurveLayer::sceneYToValue(const double y) const {
    const auto yMin = paddingTopBottom;
    const auto yMax = m_sceneHeight - paddingTopBottom;
    const auto availableHeight = yMax - yMin;
    if (availableHeight <= 0)
        return m_properties->defaultValue;
    const auto value = 1 - (y - yMin) / availableHeight;
    const auto clippedValue = MathUtils::clip(value, 0, 1);
    const auto normalizedValue =
        m_valueViewportMinimum + clippedValue * (m_valueViewportMaximum - m_valueViewportMinimum);
    const auto scaledValue = m_properties->valueFromNormalized(normalizedValue);
    return scaledValue;
}

void ParamCurveLayer::drawGraduates(QPainter *painter) const {
    const bool isBackground = backgroundLayer();
    if (isBackground || !m_properties->showDivision)
        return;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);
    QPen pen;
    pen.setWidthF(1);
    pen.setColor(m_graduateColor);
    painter->setPen(pen);
    const int step = m_properties->divisionValue;
    const auto min = m_properties->minimum;
    const auto max = m_properties->maximum;
    for (int i = min; i <= max; i += step) {
        constexpr int lineLength = 4;
        const auto y = valueToItemY(i);
        painter->drawLine(0, y, lineLength, y);
    }
}

void ParamCurveLayer::draw(QPainter *painter, double dpr, TransformLabel *label) const {
    drawGraduates(painter);
    painter->setBrush(Qt::NoBrush);

    const bool foreground = !backgroundLayer();
    constexpr auto penWidth = 1.5;
    QPen pen;
    pen.setWidthF(penWidth);
    const bool hasEdits = !m_drawCurvesEdited.isEmpty() || !m_anchorCurvesEdited.isEmpty();
    if (m_properties->displayMode == ParamProperties::DisplayMode::CurveOnly) {
        painter->setBrush(Qt::NoBrush);
        if (m_baseCurveVisible && !m_drawCurvesOriginal.isEmpty()) {
            pen.setColor(m_originalCurveColor);
            painter->setPen(pen);
            drawCurveBorder(painter, m_drawCurvesOriginal, dpr);
        }
        if (hasEdits) {
            auto editedColor = resolvedEditedCurveColor();
            editedColor.setAlpha(foreground ? 230 : 60);
            pen.setColor(editedColor);
            drawEditedCurveBorders(painter, pen, dpr);
        }
    } else {
        painter->setPen(Qt::NoPen);
        if (foreground) {
            if (m_properties->displayMode == ParamProperties::DisplayMode::FillFromBottom) {
                const auto ci = curveTrackColorIndex();
                QLinearGradient gradient(0, 0, 0, m_viewport.height());
                gradient.setColorAt(0, AppColorPalette::instance()->paramFillTop(ci));
                gradient.setColorAt(1, AppColorPalette::instance()->paramFillBottom(ci));
                painter->setBrush(gradient);
            } else if (m_properties->displayMode == ParamProperties::DisplayMode::FillFromDefault) {
                painter->setBrush(
                    AppColorPalette::instance()->paramFillFlat(curveTrackColorIndex()));
            }
        } else {
            painter->setBrush(m_backgroundLayerColor);
        }

        DrawCurveList base;
        DrawCurve *baseCurve = nullptr;
        if (m_baseCurveVisible && m_properties->valueType == ParamProperties::ValueType::Relative) {
            const int start = MathUtils::roundDown(qRound(firstVisibleTick()), 5);
            const int end = MathUtils::round(qRound(lastVisibleTick()), 5) + 5;
            baseCurve = new DrawCurve(-1);
            baseCurve->setLocalStart(start);
            for (int i = start; i <= end; i += 5)
                baseCurve->appendValue(m_properties->defaultValue);
            base.append(baseCurve);
        } else if (m_baseCurveVisible) {
            base = m_drawCurvesOriginal;
        }
        if (hasEdits) {
            auto layers = m_drawCurvesEdited;
            layers.append(m_anchorCurvesEdited);
            const auto edited = AppModelUtils::mergeCurves({}, layers);
            const auto curves = AppModelUtils::mergeCurves(base, edited);
            drawCurvePolygon(painter, curves, dpr);
            qDeleteAll(curves);
            qDeleteAll(edited);
        } else
            drawCurvePolygon(painter, base, dpr);

        if (baseCurve && m_properties->showDefaultValue) {
            painter->setBrush(Qt::NoBrush);
            pen.setColor(foreground ? AppColorPalette::instance()->paramLine(curveTrackColorIndex())
                                    : m_backgroundLayerColor);
            painter->setPen(pen);
            drawCurveBorder(painter, base, dpr);
        }

        if (foreground && hasEdits) {
            painter->setBrush(Qt::NoBrush);
            pen.setColor(resolvedEditedCurveColor());
            drawEditedCurveBorders(painter, pen, dpr);
        }
        delete baseCurve;
    }
    drawCurveTransformOverlay(painter, label);
}

QPainterPath ParamCurveLayer::anchorCoveragePath() const {
    QPainterPath path;
    const auto top = curveRect().top() - 2.0;
    const auto height = curveRect().height() + 4.0;
    for (const auto *curve : m_anchorCurvesEdited) {
        if (!curve || curve->values().size() < 2)
            continue;
        const auto left = localX(curve->localStart());
        const auto right = localX(curve->localEndTick());
        if (right <= curveRect().left() || left >= curveRect().right())
            continue;
        const auto clippedLeft = std::max(left, curveRect().left());
        const auto clippedRight = std::min(right, curveRect().right());
        path.addRect(QRectF(clippedLeft, top, clippedRight - clippedLeft, height));
    }
    return path;
}

void ParamCurveLayer::drawEditedCurveBorders(QPainter *painter, const QPen &pen, double dpr) const {
    const auto anchorCoverage = anchorCoveragePath();
    if (!m_drawCurvesEdited.isEmpty()) {
        QPainterPath fullPath;
        fullPath.addRect(curveRect().adjusted(-2, -2, 2, 2));
        const auto solidPath = fullPath.subtracted(anchorCoverage);
        if (!solidPath.isEmpty()) {
            painter->save();
            painter->setClipPath(solidPath, Qt::IntersectClip);
            painter->setPen(pen);
            drawCurveBorder(painter, m_drawCurvesEdited, dpr);
            painter->restore();
        }
        if (!anchorCoverage.isEmpty()) {
            auto dashedPen = pen;
            dashedPen.setStyle(Qt::CustomDashLine);
            dashedPen.setDashPattern({4.0, 3.0});
            painter->save();
            painter->setClipPath(anchorCoverage, Qt::IntersectClip);
            painter->setPen(dashedPen);
            drawCurveBorder(painter, m_drawCurvesEdited, dpr);
            painter->restore();
        }
    }

    if (!m_anchorCurvesEdited.isEmpty()) {
        painter->setPen(pen);
        drawCurveBorder(painter, m_anchorCurvesEdited, dpr);
    }
}

void ParamCurveLayer::pressAt(const QPointF &position, Qt::MouseButton button) {
    if (backgroundLayer())
        return;

    if (m_curveTransformKind) {
        transformPress(position, button);
        return;
    }

    if (m_mouseDown) {
        qWarning() << "Ignored curve press while another button is held";
        return;
    }
    m_editType = DrawCurveEditUtils::strokeMode(button, m_eraseMode, m_traceMode);
    if (m_editType == StrokeMode::None)
        return;
    m_mouseDown = true;
    m_mouseDownButton = button;
    cancelRequested = false;
    notifyEdit(EditNotification::Started);
    AppModelUtils::copyCurves(m_drawCurvesEdited, m_drawCurvesEditedBak);
    const auto scenePos = (position + m_viewport.topLeft()).toPoint();
    auto tick = MathUtils::round(static_cast<int>(tickAtSceneX(scenePos.x())), 5);
    if (tick < 0) {
        tick = 0;
        qDebug() << "mousePressEvent: Negative tick, clipped to 0";
    }
    const auto value = static_cast<int>(sceneYToValue(scenePos.y()));

    m_mouseDownPos = QPoint(tick, value);
    m_prevPos = m_mouseDownPos;

    if (m_editType != StrokeMode::Erase) {
        m_drawStroke = DrawCurveEditUtils::beginStroke(m_drawCurvesEdited, m_mouseDownPos);
        if (m_editType == StrokeMode::Trace)
            m_traceSource.capture(m_drawCurvesOriginal);
    }
}

void ParamCurveLayer::moveAt(const QPointF &position) {
    if (m_curveTransformKind) {
        transformMove(position);
        return;
    }
    if (cancelRequested || m_editType == StrokeMode::None || backgroundLayer() || m_mouseDown == false)
        return;

    const auto scenePos = (position + m_viewport.topLeft());
    auto tick = MathUtils::round(static_cast<int>(tickAtSceneX(scenePos.x())), 5);
    if (tick < 0)
        tick = 0;
    const auto value = static_cast<int>(sceneYToValue(scenePos.y()));
    const auto curPos = QPoint(tick, value);

    const auto [startTick, endTick] =
        DrawCurveEditUtils::strokeTickRange(m_prevPos.x(), curPos.x());

    bool changed = false;
    if (m_editType == StrokeMode::Erase) {
        changed = AppModelUtils::eraseDrawCurveRange(m_drawCurvesEdited, startTick, endTick);
    } else {
        const DrawCurveEditUtils::ValueProvider valueAtTick =
            m_editType == StrokeMode::Trace
                ? DrawCurveEditUtils::ValueProvider(
                      [this](const int sampleTick) { return m_traceSource.valueAt(sampleTick); })
                : DrawCurveEditUtils::ValueProvider(
                      [previous = m_prevPos, current = curPos](const int sampleTick) {
                          return std::optional<int>(
                              qRound(MathUtils::linearValueAt(previous, current, sampleTick)));
                      });
        changed = DrawCurveEditUtils::updateStroke(m_drawCurvesEdited, m_drawStroke, m_prevPos,
                                                   curPos, valueAtTick);
    }

    m_mouseMoved = m_mouseMoved || changed;
    m_prevPos = curPos;
    invalidateCurves();
}

void ParamCurveLayer::hoverAt(const QPointF &position) {
    if (m_curveTransformKind)
        updateCurveTransformCursor(position);
}

void ParamCurveLayer::leave() {
    setCurveTransformHover(-1);
    applyCurveCursor(std::nullopt);
}

void ParamCurveLayer::releaseAt(const QPointF &position, Qt::MouseButton button) {
    if (m_curveTransformKind) {
        transformRelease(position, button);
        return;
    }
    if (!m_mouseDown)
        return;
    if (button != m_mouseDownButton) {
        qWarning() << "Ignored curve release for a different button";
        return;
    }
    if (!cancelRequested) {
        moveAt(position);
        commitAction();
    }
}

void ParamCurveLayer::ungrab() {
    if (m_curveTransformKind && m_curveTransform.phase() == CurveTransform::Phase::Transforming)
        cancelCurveTransform(true);
    else if (!m_curveTransformKind && m_mouseDown)
        discardAction();
}

bool ParamCurveLayer::cancelEditState() {
    const bool hadEdit = m_mouseDown || m_editType != StrokeMode::None || m_mouseMoved ||
                         m_drawStroke.newCurveCreated || !m_drawCurvesEditedBak.isEmpty();
    if (!hadEdit)
        return false;

    const bool shouldRestoreBackup = m_editType != StrokeMode::None || m_mouseMoved ||
                                     m_drawStroke.newCurveCreated ||
                                     !m_drawCurvesEditedBak.isEmpty();
    if (shouldRestoreBackup) {
        for (const auto curve : m_drawCurvesEdited)
            delete curve;
        m_drawCurvesEdited = m_drawCurvesEditedBak;
        m_drawCurvesEditedBak.clear();
    }

    m_drawStroke = {};
    m_traceSource.clear();
    m_editType = StrokeMode::None;
    m_mouseMoved = false;
    cancelRequested = true;
    m_mouseDown = false;
    m_mouseDownButton = Qt::NoButton;
    return true;
}

void ParamCurveLayer::reloadCurveTransformSource() {
    if (!m_curveTransformKind)
        return;
    m_curveTransformConfig.kind = *m_curveTransformKind;
    m_curveTransformConfig.properties = m_properties;
    m_curveTransform.setSource(m_drawCurvesOriginal, m_drawCurvesEdited, m_curveTransformConfig);
}

void ParamCurveLayer::applyCurveTransformPreview() {
    auto preview = m_curveTransform.buildEditedPreview();
    qDeleteAll(m_drawCurvesEdited);
    m_drawCurvesEdited = std::move(preview);
    invalidateCurves();
}

bool ParamCurveLayer::cancelCurveTransform(const bool notifyDiscard) {
    if (m_curveTransform.phase() == CurveTransform::Phase::Idle)
        return false;
    const auto wasTransforming = m_curveTransform.phase() == CurveTransform::Phase::Transforming;
    m_curveTransform.cancel();
    applyCurveTransformPreview();
    resetCurveTransformBoundaryDrag();
    m_mouseDown = false;
    m_mouseDownButton = Qt::NoButton;
    applyCurveCursor(Qt::ArrowCursor);
    setCurveTransformHover(-1);
    if (notifyDiscard && wasTransforming)
        notifyEdit(EditNotification::Discarded);
    return true;
}

void ParamCurveLayer::finishCurveTransform() {
    if (m_curveTransform.phase() != CurveTransform::Phase::Transforming)
        return;
    const auto changed = m_curveTransform.hasEffectiveChange();
    if (changed) {
        m_curveTransform.cancel();
        publishEdit(editedCurves());
        reloadCurveTransformSource();
    } else {
        m_curveTransform.cancel();
        applyCurveTransformPreview();
    }
    resetCurveTransformBoundaryDrag();
    m_mouseDown = false;
    m_mouseDownButton = Qt::NoButton;
    applyCurveCursor(Qt::ArrowCursor);
    setCurveTransformHover(-1);
    invalidateCurves();
    if (changed)
        notifyEdit(EditNotification::Committed);
    else
        notifyEdit(EditNotification::Discarded);
}

void ParamCurveLayer::transformPress(const QPointF &position, Qt::MouseButton button) {
    if (button == Qt::RightButton) {
        cancelCurveTransform(true);
        return;
    }
    if (button != Qt::LeftButton || m_mouseDown)
        return;

    const auto phase = m_curveTransform.phase();
    if (phase == CurveTransform::Phase::Idle) {
        m_mouseDown = true;
        m_mouseDownButton = button;
        m_transformDragStartItemPos = position;
        m_transformDragStartScenePos = (position + m_viewport.topLeft());
        m_curveTransform.beginSelection(
            qRound(tickAtSceneX((position + m_viewport.topLeft()).x())));
        invalidateCurves();
        return;
    }
    if (phase != CurveTransform::Phase::Adjusting)
        return;

    if (curveTransformFactorHandleRect().contains(position)) {
        if (!m_curveTransform.beginTransform())
            return;
        m_mouseDown = true;
        m_mouseDownButton = button;
        m_transformDragStartItemPos = position;
        m_transformDragStartScenePos = (position + m_viewport.topLeft());
        applyCurveCursor(Qt::SizeVerCursor);
        notifyEdit(EditNotification::Started);
        invalidateCurves();
        return;
    }

    const auto positions = curveTransformBoundaryPositions();
    const auto nearestIndex = curveTransformBoundaryIndexAt(position.x());
    if (nearestIndex >= 0) {
        m_mouseDown = true;
        m_mouseDownButton = button;
        m_transformBoundaryDragging = true;
        m_transformBoundaryInitialIndex = nearestIndex;
        m_transformBoundaryStartPositions = positions;
        m_transformDragStartItemPos = position;
        m_transformDragStartScenePos = (position + m_viewport.topLeft());

        const auto position = positions.at(nearestIndex);
        auto overlapCount = 0;
        for (const auto candidate : positions) {
            if (qFuzzyCompare(candidate + 1.0, position + 1.0))
                ++overlapCount;
        }
        m_transformBoundaryResolved = overlapCount == 1;
        if (m_transformBoundaryResolved) {
            m_transformBoundary = curveTransformBoundaryAt(nearestIndex);
            m_curveTransform.beginBoundaryDrag(m_transformBoundary);
        }
        applyCurveCursor(Qt::SizeHorCursor);
        return;
    }

    if (curveTransformVerticalDragAreaContains(position)) {
        if (!m_curveTransform.beginTransform())
            return;
        m_mouseDown = true;
        m_mouseDownButton = button;
        m_transformDragStartItemPos = position;
        m_transformDragStartScenePos = (position + m_viewport.topLeft());
        applyCurveCursor(Qt::SizeVerCursor);
        notifyEdit(EditNotification::Started);
        invalidateCurves();
        return;
    }

    const auto &bounds = m_curveTransform.bounds();
    const auto x = position.x();
    if (x < localX(bounds.c) || x > localX(bounds.d))
        cancelCurveTransform(false);
}

void ParamCurveLayer::transformMove(const QPointF &position) {
    if (!m_mouseDown)
        return;
    const auto phase = m_curveTransform.phase();
    if (phase == CurveTransform::Phase::Selecting) {
        m_curveTransform.updateSelection(
            qRound(tickAtSceneX((position + m_viewport.topLeft()).x())));
        applyCurveTransformPreview();
        return;
    }
    if (phase == CurveTransform::Phase::Adjusting && m_transformBoundaryDragging) {
        const auto delta = position.x() - m_transformDragStartItemPos.x();
        if (!m_transformBoundaryResolved) {
            constexpr double dragThreshold = 3.0;
            if (std::abs(delta) <= dragThreshold)
                return;
            const auto resolved = OverlappingHandleResolver::resolve(
                m_transformBoundaryStartPositions, m_transformBoundaryInitialIndex, delta);
            m_transformBoundary = curveTransformBoundaryAt(resolved);
            m_transformBoundaryResolved = true;
            m_curveTransform.beginBoundaryDrag(m_transformBoundary);
        }
        m_curveTransform.updateBoundaryDrag(
            qRound(tickAtSceneX((position + m_viewport.topLeft()).x())));
        applyCurveCursor(Qt::SizeHorCursor);
        applyCurveTransformPreview();
        return;
    }
    if (phase == CurveTransform::Phase::Transforming) {
        const auto delta = (position + m_viewport.topLeft()).y() - m_transformDragStartScenePos.y();
        m_curveTransform.updateTransform(delta);
        applyCurveCursor(Qt::SizeVerCursor);
        applyCurveTransformPreview();
    }
}

void ParamCurveLayer::transformRelease(const QPointF &position, Qt::MouseButton button) {
    if (!m_mouseDown || button != m_mouseDownButton)
        return;
    const auto phase = m_curveTransform.phase();
    if ((phase == CurveTransform::Phase::Adjusting && m_transformBoundaryDragging) ||
        phase == CurveTransform::Phase::Transforming) {
        transformMove(position);
    }
    m_mouseDown = false;
    m_mouseDownButton = Qt::NoButton;
    if (phase == CurveTransform::Phase::Selecting) {
        m_curveTransform.finishSelection(
            qRound(tickAtSceneX((position + m_viewport.topLeft()).x())));
        applyCurveTransformPreview();
    } else if (phase == CurveTransform::Phase::Adjusting && m_transformBoundaryDragging) {
        resetCurveTransformBoundaryDrag();
        invalidateCurves();
    } else if (phase == CurveTransform::Phase::Transforming) {
        finishCurveTransform();
    }
    updateCurveTransformCursor(position);
}

void ParamCurveLayer::resetCurveTransformBoundaryDrag() {
    m_curveTransform.endBoundaryDrag();
    m_transformBoundaryDragging = false;
    m_transformBoundaryResolved = false;
    m_transformBoundaryInitialIndex = -1;
    m_transformBoundary = CurveTransform::Boundary::None;
}

void ParamCurveLayer::updateCurveTransformCursor(const QPointF &itemPos) {
    if (!m_curveTransformKind || m_curveTransform.phase() == CurveTransform::Phase::Idle ||
        m_curveTransform.phase() == CurveTransform::Phase::Selecting) {
        setCurveTransformHover(-1);
        applyCurveCursor(Qt::ArrowCursor);
        return;
    }
    if (m_curveTransform.phase() == CurveTransform::Phase::Transforming) {
        setCurveTransformHover(-1);
        applyCurveCursor(Qt::SizeVerCursor);
        return;
    }
    if (curveTransformFactorHandleRect().contains(itemPos)) {
        setCurveTransformHover(-1);
        applyCurveCursor(Qt::SizeVerCursor);
        return;
    }
    const auto boundaryIndex = curveTransformBoundaryIndexAt(itemPos.x());
    if (m_transformBoundaryDragging || boundaryIndex >= 0) {
        setCurveTransformHover(boundaryIndex);
        applyCurveCursor(Qt::SizeHorCursor);
        return;
    }
    setCurveTransformHover(-1);
    applyCurveCursor(curveTransformVerticalDragAreaContains(itemPos) ? Qt::SizeVerCursor
                                                                     : Qt::ArrowCursor);
}

void ParamCurveLayer::setCurveTransformHover(const int boundaryIndex) {
    if (m_curveTransformHoveredBoundary == boundaryIndex)
        return;
    m_curveTransformHoveredBoundary = boundaryIndex;
    invalidateCurves();
}

QRectF ParamCurveLayer::curveTransformFactorHandleRect() const {
    const auto &bounds = m_curveTransform.bounds();
    constexpr double width = 54.0;
    constexpr double height = 24.0;
    const auto center = (localX(bounds.a) + localX(bounds.b)) * 0.5;
    return {center - width * 0.5, curveRect().top() + 8.0, width, height};
}

QVector<double> ParamCurveLayer::curveTransformBoundaryPositions() const {
    const auto &bounds = m_curveTransform.bounds();
    return {localX(bounds.c), localX(bounds.a), localX(bounds.b), localX(bounds.d)};
}

CurveTransform::Boundary ParamCurveLayer::curveTransformBoundaryAt(const int index) const {
    switch (index) {
        case 0:
            return CurveTransform::Boundary::C;
        case 1:
            return CurveTransform::Boundary::A;
        case 2:
            return CurveTransform::Boundary::B;
        case 3:
            return CurveTransform::Boundary::D;
        default:
            return CurveTransform::Boundary::None;
    }
}

int ParamCurveLayer::curveTransformBoundaryIndexAt(const double itemX) const {
    if (m_curveTransform.phase() != CurveTransform::Phase::Adjusting ||
        !m_curveTransform.bounds().isValid()) {
        return -1;
    }
    const auto positions = curveTransformBoundaryPositions();
    constexpr double hitRadius = 5.0;
    int nearestIndex = -1;
    double nearestDistance = hitRadius + 1.0;
    for (int i = 0; i < positions.size(); ++i) {
        const auto distance = std::abs(itemX - positions.at(i));
        if (distance <= hitRadius && distance < nearestDistance) {
            nearestIndex = i;
            nearestDistance = distance;
        }
    }
    return nearestIndex;
}

bool ParamCurveLayer::curveTransformVerticalDragAreaContains(const QPointF &itemPos) const {
    if (m_curveTransform.phase() != CurveTransform::Phase::Adjusting ||
        !m_curveTransform.bounds().isValid()) {
        return false;
    }
    if (curveTransformFactorHandleRect().contains(itemPos))
        return true;
    const auto &bounds = m_curveTransform.bounds();
    const auto left = localX(bounds.a);
    const auto right = localX(bounds.b);
    return QRectF(QPointF(left, curveRect().top()), QPointF(right, curveRect().bottom()))
        .normalized()
        .contains(itemPos);
}

void ParamCurveLayer::drawCurveTransformOverlay(QPainter *painter, TransformLabel *label) const {
    if (!m_curveTransformKind || m_curveTransform.phase() == CurveTransform::Phase::Idle ||
        !m_curveTransform.bounds().isValid())
        return;

    const auto &bounds = m_curveTransform.bounds();
    const auto c = localX(bounds.c);
    const auto a = localX(bounds.a);
    const auto b = localX(bounds.b);
    const auto d = localX(bounds.d);
    const auto top = curveRect().top();
    const auto height = curveRect().height();
    const auto *theme = ThemeManager::instance();

    painter->save();
    painter->setClipRect(curveRect());
    const auto shoulderColor = theme->semanticColor(ThemeToken::EditorTransformShoulderFill);
    const auto targetColor = theme->semanticColor(ThemeToken::EditorTransformTargetFill);
    painter->fillRect(QRectF(c, top, a - c, height), shoulderColor);
    painter->fillRect(QRectF(a, top, b - a, height), targetColor);
    painter->fillRect(QRectF(b, top, d - b, height), shoulderColor);

    constexpr double boundaryPenWidth = 1.5;
    const auto boundaryColor = theme->semanticColor(ThemeToken::EditorTransformBoundary);
    const auto boundaryHoverColor = theme->semanticColor(ThemeToken::EditorTransformBoundaryHover);
    QPen boundaryPen(boundaryColor, boundaryPenWidth);
    int boundaryIndex = 0;
    for (const auto x : {c, a, b, d}) {
        boundaryPen.setColor(boundaryIndex == m_curveTransformHoveredBoundary ? boundaryHoverColor
                                                                              : boundaryColor);
        painter->setPen(boundaryPen);
        painter->drawLine(QPointF(x, top), QPointF(x, top + height));
        ++boundaryIndex;
    }

    if (m_curveTransform.phase() == CurveTransform::Phase::Adjusting ||
        m_curveTransform.phase() == CurveTransform::Phase::Transforming) {
        const auto handle = curveTransformFactorHandleRect();
        painter->setBrush(theme->semanticColor(ThemeToken::EditorTransformHandleFill));
        painter->setPen(QPen(theme->semanticColor(ThemeToken::EditorTransformHandleBorder), boundaryPenWidth));
        painter->drawRoundedRect(handle, 4.0, 4.0);
        const auto color = theme->semanticColor(ThemeToken::EditorTransformHandleText);
        const auto text = QString::number(qRound(m_curveTransform.factor() * 100.0)) + "%";
        if (label) {
            *label = {handle, color, text};
        } else {
            painter->setPen(color);
            painter->drawText(handle, Qt::AlignCenter, text);
        }
    }
    painter->restore();
}

double ParamCurveLayer::valueToItemY(const double value) const {
    return valueToSceneY(value) - m_viewport.top();
}

void ParamCurveLayer::drawCurveBorder(QPainter *painter, const QList<DrawCurve *> &curves,
                                      double dpr) const {
    if (dpr <= 0)
        dpr = painter->device()->devicePixelRatioF();
    auto drawCurve = [painter, this, dpr](const DrawCurve &curve) {
        const auto pixelsPerTick = std::abs(localX(1.0) - localX(0.0));
        const auto indices = CurveRenderUtils::sampleCurve(curve, firstVisibleTick(),
                                                           lastVisibleTick(), pixelsPerTick, dpr)
                                 .pointIndices;
        if (indices.isEmpty())
            return;

        const auto start = curve.localStart();
        const auto firstIndex = indices.first();
        const auto x = localX(start + firstIndex * curve.step);
        const auto y = valueToItemY(curve.values().at(firstIndex));
        const QPointF visibleFirstPoint(x, y);

        if (m_showDebugInfo) {
            const auto firstValue = curve.values().first();
            const auto firstPos = QPointF(localX(start), valueToItemY(firstValue));
            painter->drawText(firstPos, QString("#%1").arg(curve.id()));
        }

        QPainterPath curvePath;
        curvePath.moveTo(visibleFirstPoint);
        for (auto index = 1; index < indices.size(); ++index) {
            const auto valueIndex = indices.at(index);
            curvePath.lineTo(localX(start + valueIndex * curve.step),
                             valueToItemY(curve.values().at(valueIndex)));
        }
        painter->drawPath(curvePath);
    };
    for (const auto curve : curves) {
        if (curve->localEndTick() < firstVisibleTick())
            continue;
        if (curve->localStart() > lastVisibleTick())
            break;
        drawCurve(*curve);
    }
}

void ParamCurveLayer::drawCurvePolygon(QPainter *painter, const QList<DrawCurve *> &curves,
                                       double dpr) const {
    auto drawCurve = [painter, this, dpr](const DrawCurve &curve) {
        const auto pixelsPerTick = std::abs(localX(1.0) - localX(0.0));
        const auto samples = CurveRenderUtils::sampleCurve(curve, firstVisibleTick(),
                                                           lastVisibleTick(), pixelsPerTick, dpr);
        if (samples.pointIndices.isEmpty())
            return;

        const auto start = curve.localStart();
        const auto firstIndex = samples.pointIndices.first();
        const auto visibleFirstPoint = QPointF(localX(start + firstIndex * curve.step),
                                               valueToItemY(curve.values().at(firstIndex)));

        const auto fillFromBottom =
            m_properties->displayMode == ParamProperties::DisplayMode::FillFromBottom;
        const auto defaultValue = m_properties->defaultValue;
        const auto baseValue = fillFromBottom ? m_sceneHeight : valueToItemY(defaultValue);

        QPainterPath fillPath;
        fillPath.moveTo(visibleFirstPoint.x(), baseValue);
        fillPath.lineTo(visibleFirstPoint);

        for (auto index = 1; index < samples.pointIndices.size(); ++index) {
            const auto valueIndex = samples.pointIndices.at(index);
            fillPath.lineTo(localX(start + valueIndex * curve.step),
                            valueToItemY(curve.values().at(valueIndex)));
        }
        const auto lastX = localX(start + samples.lastVisitedIndex * curve.step);
        fillPath.lineTo(lastX, baseValue);
        painter->drawPath(fillPath);
    };

    for (const auto curve : curves) {
        if (curve->localEndTick() < firstVisibleTick())
            continue;
        if (curve->localStart() > lastVisibleTick())
            break;
        drawCurve(*curve);
    }
}
