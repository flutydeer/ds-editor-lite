#include "SpeakerMixEditorView.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "UI/Utils/SpeakerMixColorResolver.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Utils/SpeakerMixUtils.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "Utils/UiLanguageManager.h"

#include <QAction>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>

using SpeakerMixModel::normalizeSpeakerMixData;
using SpeakerMixModel::SingerSourceMode;
using SpeakerMixModel::SpeakerMixData;

namespace {
    QVector<double> toVector(const QList<double> &values) {
        QVector<double> result;
        result.reserve(values.size());
        for (const double value : values)
            result.append(value);
        return result;
    }

    QList<double> toList(const QVector<double> &values) {
        QList<double> result;
        result.reserve(values.size());
        for (const double value : values)
            result.append(value);
        return result;
    }
}

SpeakerMixEditorView::SpeakerMixEditorView(QQuickItem *parent) : PixelAlignedPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);

    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { refreshThemeColors(); });
    refreshThemeColors();
    if (const auto *langMgr = UiLanguageManager::instance()) {
        connect(langMgr, &UiLanguageManager::languageChanged, this,
                [this] { syncWorkingFromCommitted(); });
    }
}

SpeakerMixEditorView::~SpeakerMixEditorView() {
    delete m_tooltip.data();
}

void SpeakerMixEditorView::setDataContext(SingingClip *clip) {
    disconnect(m_voiceConnection);
    const auto updateMix = [this, clip] {
        m_referenceSpeakers = clip ? clip->singerInfo().speakers() : QList<SpeakerInfo>{};
        m_committedData = clip ? normalizeSpeakerMixData(clip->speakerMixData()) : SpeakerMixData{};
        syncWorkingFromCommitted();
    };
    if (clip)
        m_voiceConnection = connect(clip, &SingingClip::voiceContextChanged, this, updateMix);
    updateMix();
}

SpeakerMixData SpeakerMixEditorView::speakerMixData() const {
    return workingMixData();
}

SpeakerMixData SpeakerMixEditorView::committedMixData() const {
    return m_committedData;
}

SpeakerMixData SpeakerMixEditorView::workingMixData() const {
    SpeakerMixData result = m_committedData;
    if (m_editable) {
        result.dynamicKeyframes = m_keyframes;
    }
    return normalizeSpeakerMixData(result);
}

bool SpeakerMixEditorView::isEditable() const {
    return m_editable;
}

void SpeakerMixEditorView::commit() {
    if (!m_editable)
        return;

    const auto data = workingMixData();
    if (data == m_committedData)
        return;

    m_committedData = data;
    Q_EMIT speakerMixEdited(m_committedData);
}

void SpeakerMixEditorView::discard() {
    syncWorkingFromCommitted();
}

const QList<SpeakerMixSpeaker> &SpeakerMixEditorView::speakers() const {
    return m_speakers;
}

const QList<SpeakerMixKeyframe> &SpeakerMixEditorView::keyframes() const {
    return m_keyframes;
}

int SpeakerMixEditorView::keyframeCount() const {
    return m_keyframes.size();
}

int SpeakerMixEditorView::selectedKeyframeIndex() const {
    return m_state.selectedKeyframeIndex;
}

double SpeakerMixEditorView::previousKeyframeTick(double currentTick) const {
    double prevTick = -1;
    for (const auto &kf : m_keyframes) {
        if (kf.tick < currentTick)
            prevTick = kf.tick;
        else
            break;
    }
    return prevTick;
}

double SpeakerMixEditorView::nextKeyframeTick(double currentTick) const {
    for (const auto &kf : m_keyframes) {
        if (kf.tick > currentTick)
            return kf.tick;
    }
    return -1;
}

void SpeakerMixEditorView::paint(QPainter *painter) {
    if (m_speakers.isEmpty() || m_keyframes.isEmpty())
        return;

    const auto dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const auto matrix = painter->deviceTransform();
    if (matrix.m11() > 0 && matrix.m22() > 0)
        painter->scale(dpr / matrix.m11(), dpr / matrix.m22());
    painter->translate(m_pixelPhase / dpr);
    painter->setRenderHint(QPainter::Antialiasing, true);
    drawStackedArea(painter);
    drawKeyframeDots(painter);
    drawSelectionRect(painter);
    if (m_dynamicBypassed) {
        painter->setPen(m_textColor);
        painter->drawText(QRectF(8, 4, width() - 16, 20), Qt::AlignRight | Qt::AlignTop,
                          tr("Bypassed"));
    }
}

void SpeakerMixEditorView::setViewport(double left, double pixelsPerTick) {
    if (m_left == left && m_pixelsPerTick == pixelsPerTick)
        return;
    m_left = left;
    m_pixelsPerTick = pixelsPerTick;
    update();
}

void SpeakerMixEditorView::setPixelPhase(const QPointF &phase) {
    if (m_pixelPhase != phase) {
        m_pixelPhase = phase;
        update();
    }
}

void SpeakerMixEditorView::hoverLeaveEvent(QHoverEvent *) {
    clearHover();
}

void SpeakerMixEditorView::clearHover() {
    m_state.hoveredKeyframeIndex = m_state.hoveredSplitIndex = -1;
    unsetCursor();
    hideSplitHoverToolTip();
    update();
}

void SpeakerMixEditorView::mouseUngrabEvent() {
    if (m_state.dragging || m_state.selecting || m_state.dragSplitIndex >= 0)
        discard();
}

void SpeakerMixEditorView::mousePressEvent(QMouseEvent *event) {
    m_lastPointerScreenPos = event->globalPosition().toPoint();

    if (!m_editable) {
        event->ignore();
        return;
    }

    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }

    forceActiveFocus(Qt::MouseFocusReason);

    const auto itemPos = event->position();
    // Tablet presses and window activation can arrive without a preceding hover move.
    updateHover(itemPos);
    const auto hit = hitTest(itemPos);

    if (hit.keyframeIndex >= 0) {
        m_state.selectedKeyframeIndex = hit.keyframeIndex;
        m_state.selectedSplitIndex = hit.splitIndex;
        m_state.selectedKeyframeIndices.clear();
        startDrag(contentPoint(event->position()));
    } else {
        m_state.selectedKeyframeIndex = -1;
        m_state.selectedSplitIndex = -1;
        m_state.selectedKeyframeIndices.clear();
        startIntervalSelection(itemPos);
    }

    update();
    event->accept();
}

void SpeakerMixEditorView::mouseMoveEvent(QMouseEvent *event) {
    m_lastPointerScreenPos = event->globalPosition().toPoint();

    if (!m_editable) {
        event->ignore();
        return;
    }

    if (event->buttons() & Qt::LeftButton) {
        if (m_state.dragging || m_state.selectedKeyframeIndex >= 0) {
            updateDrag(contentPoint(event->position()), event->modifiers());
        } else if (m_state.selecting) {
            updateIntervalSelection(event->position());
        }
    } else {
        updateHover(event->position());
    }
    update();
    event->accept();
}

void SpeakerMixEditorView::mouseReleaseEvent(QMouseEvent *event) {
    m_lastPointerScreenPos = event->globalPosition().toPoint();

    if (!m_editable) {
        event->ignore();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        if (m_state.dragging || m_state.dragSplitIndex >= 0) {
            endDrag();
        } else if (m_state.selecting) {
            endIntervalSelection();
        }
    }
    update();
    event->accept();
}

void SpeakerMixEditorView::mouseDoubleClickEvent(QMouseEvent *event) {
    if (!m_editable) {
        event->ignore();
        return;
    }

    if (event->button() != Qt::LeftButton)
        return;

    const auto itemPos = event->position();
    const auto hit = hitTest(itemPos);
    if (hit.keyframeIndex < 0) {
        const int tick = static_cast<int>(tickAt(itemPos.x()));
        addKeyframeAt(tick);
        commit();
    }
    update();
    event->accept();
}

void SpeakerMixEditorView::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position(), event->globalPosition());
    event->accept();
}

void SpeakerMixEditorView::hoverAt(const QPointF &position, const QPointF &globalPosition) {
    m_lastPointerScreenPos = globalPosition.toPoint();
    updateHover(position);
    update();
}

void SpeakerMixEditorView::interruptPointer() {
    mouseUngrabEvent();
    clearHover();
}

bool SpeakerMixEditorView::handleEditorKey(int key, bool activate) {
    if (!m_editable || (key != Qt::Key_Delete && key != Qt::Key_Escape))
        return false;
    if (activate) {
        if (key == Qt::Key_Delete)
            deleteSelection();
        else
            discard();
    }
    return true;
}

void SpeakerMixEditorView::keyPressEvent(QKeyEvent *event) {
    event->setAccepted(handleEditorKey(event->key(), true));
}

void SpeakerMixEditorView::showContextMenu(const QPointF &position, const QPoint &globalPosition) {
    if (!m_editable)
        return;

    const auto hit = hitTest(position);

    if (hit.keyframeIndex < 0)
        return;

    if (hit.keyframeIndex != m_state.selectedKeyframeIndex) {
        m_state.selectedKeyframeIndex = hit.keyframeIndex;
        m_state.selectedSplitIndex = hit.splitIndex;
        m_state.selectedKeyframeIndices.clear();
        update();
    }

    auto &kf = m_keyframes[hit.keyframeIndex];
    const bool isInitial = (kf.tick == 0);

    auto menu = std::make_unique<QuickMenu>();

    auto *deleteAction = menu->addAction(tr("Delete"));
    deleteAction->setEnabled(!isInitial);
    connect(deleteAction, &QAction::triggered, this, &SpeakerMixEditorView::deleteSelection);

    EditorContextMenuPresenter::popup(std::move(menu), this, globalPosition);
}

void SpeakerMixEditorView::deleteSelection() {
    if (!m_editable)
        return;
    const auto before = workingMixData();
    deleteSelectedKeyframe();
    if (workingMixData() != before)
        commit();
    update();
}

QList<double> SpeakerMixEditorView::interpolateWeights(const double tick) const {
    if (m_keyframes.isEmpty())
        return {};
    const auto stored = SpeakerMixModel::interpolateSpeakerMixWeights(m_keyframes, tick);
    return toList(SpeakerMixUtils::storedWeightsToFull(stored, m_speakers.size()));
}

void SpeakerMixEditorView::drawStackedArea(QPainter *painter) const {
    const double viewWidth = width();
    const double viewHeight = height();
    const int n = m_speakers.size();

    if (viewWidth <= 0 || viewHeight <= 0)
        return;

    const double areaTop = kPadding;
    const double areaHeight = viewHeight - 2 * kPadding;

    QList<QPainterPath> fillPaths;
    QList<QPainterPath> borderPaths;
    QList<QList<double>> splitEdges;
    fillPaths.reserve(n);
    borderPaths.reserve(n);
    splitEdges.reserve(n - 1);
    for (int i = 0; i < n; i++)
        fillPaths.append(QPainterPath());
    for (int i = 0; i < n; i++)
        borderPaths.append(QPainterPath());
    for (int i = 0; i < n - 1; i++) {
        splitEdges.append(QList<double>());
    }

    const double step = 1.0;
    const int sampleCount = static_cast<int>(viewWidth / step) + 1;

    for (int s = 0; s <= sampleCount; s++) {
        const double localX = s * step;
        const double tick = tickAt(localX);
        const auto weights = interpolateWeights(tick);

        double cumulative = 0;
        for (int i = 0; i < n - 1; i++) {
            cumulative += weights[i];
            splitEdges[i].append(areaTop + areaHeight * cumulative);
        }
    }

    for (int i = 0; i < n; i++) {
        QPainterPath &path = fillPaths[i];

        const auto topYAt = [&](int sample) {
            return (i == 0) ? areaTop : splitEdges[i - 1][sample];
        };
        const auto bottomYAt = [&](int sample) {
            return (i == n - 1) ? (areaTop + areaHeight) : splitEdges[i][sample];
        };

        path.moveTo(0, topYAt(0));
        for (int s = 0; s <= sampleCount; s++) {
            const double localX = s * step;
            path.lineTo(localX, topYAt(s));
        }

        for (int s = sampleCount; s >= 0; s--) {
            const double localX = s * step;
            path.lineTo(localX, bottomYAt(s));
        }

        path.closeSubpath();
    }

    for (int i = 0; i < n; i++) {
        QPainterPath &border = borderPaths[i];
        const auto borderYAt = [&](int sample) {
            return (i == 0) ? areaTop : splitEdges[i - 1][sample];
        };

        border.moveTo(0, borderYAt(0));
        for (int s = 1; s <= sampleCount; s++) {
            const double localX = s * step;
            border.lineTo(localX, borderYAt(s));
        }
    }

    for (int i = 0; i < n; i++) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_speakers[i].fillColor);
        painter->drawPath(fillPaths[i]);
    }

    painter->setBrush(Qt::NoBrush);
    for (int i = 0; i < n; i++) {
        painter->setPen(QPen(m_speakers[i].lineColor, 1.5));
        painter->drawPath(borderPaths[i]);
    }
}

void SpeakerMixEditorView::drawKeyframeDots(QPainter *painter) const {
    const double viewHeight = height();
    const int n = m_speakers.size();
    const double areaTop = kPadding;
    const double areaHeight = viewHeight - 2 * kPadding;

    for (auto &kf : m_keyframes) {
        const double localX = tickToItemX(kf.tick);

        if (localX < -kDotRadius || localX > width() + kDotRadius)
            continue;

        const int kfIndex = &kf - &m_keyframes.first();
        const bool isKfSelected = (kfIndex == m_state.selectedKeyframeIndex) ||
                                  m_state.selectedKeyframeIndices.contains(kfIndex);

        if (kf.tick != 0) {
            const bool hovered = kfIndex == m_state.hoveredKeyframeIndex;
            painter->setPen(QPen(hovered ? m_keyframeLineHoverColor : m_keyframeLineColor, 1.5));
            painter->drawLine(QPointF(localX, areaTop), QPointF(localX, areaTop + areaHeight));
        }

        const auto weights = interpolateWeights(kf.tick);
        const auto drawDot = [&](const int speakerIndex, const QPointF &center, const bool selected,
                                 const bool clipInnerBottom = false) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(m_speakers[speakerIndex].fillColor);
            painter->drawEllipse(center, kDotRadius, kDotRadius);

            painter->setBrush(selected ? m_selectedDotColor : m_speakers[speakerIndex].lineColor);
            painter->drawEllipse(center, kInnerDotRadius, kInnerDotRadius);
        };

        drawDot(0, QPointF(localX, areaTop), isKfSelected, true);

        double cumulative = 0;
        for (int i = 0; i < n - 1; i++) {
            cumulative += weights[i];
            const double y = areaTop + areaHeight * cumulative;

            const bool isSelected = isKfSelected || (kfIndex == m_state.selectedKeyframeIndex &&
                                                     i == m_state.selectedSplitIndex);
            const int speakerIndex = i + 1;

            drawDot(speakerIndex, QPointF(localX, y), isSelected);
        }
    }
}

void SpeakerMixEditorView::drawSelectionRect(QPainter *painter) const {
    if (!m_state.selecting)
        return;

    const auto rect = m_state.selectionRect;
    if (rect.width() <= 0)
        return;

    painter->setPen(Qt::NoPen);
    painter->setBrush(m_selectionFillColor);
    painter->drawRect(rect);

    painter->setPen(QPen(m_selectionBorderColor, 1.0));
    painter->drawLine(QPointF(rect.left(), rect.top()), QPointF(rect.left(), rect.bottom()));
    painter->drawLine(QPointF(rect.right(), rect.top()), QPointF(rect.right(), rect.bottom()));
}

SpeakerMixHitResult SpeakerMixEditorView::hitTest(const QPointF &itemPos) const {
    const double viewHeight = height();
    const int n = m_speakers.size();
    const double areaTop = kPadding;
    const double areaHeight = viewHeight - 2 * kPadding;

    for (int ki = m_keyframes.size() - 1; ki >= 0; --ki) {
        const auto &kf = m_keyframes[ki];
        const double localX = tickToItemX(kf.tick);
        const double dx = itemPos.x() - localX;

        if (std::abs(dx) > kHitRadius)
            continue;

        const auto weights = interpolateWeights(kf.tick);
        double cumulative = 0;
        QVector<double> splitYs;
        splitYs.reserve(n - 1);
        for (int i = 0; i < n - 1; i++) {
            cumulative += weights[i];
            splitYs.append(areaTop + areaHeight * cumulative);
        }

        for (int i = splitYs.size() - 1; i >= 0; --i) {
            const double y = splitYs[i];
            const double dy = itemPos.y() - y;
            if (std::abs(dy) <= kHitRadius)
                return {ki, i};
        }

        if (std::abs(itemPos.y() - areaTop) <= kHitRadius)
            return {};

        return {ki, -1};
    }

    return {};
}

double SpeakerMixEditorView::cumWeightAtSplit(const SpeakerMixKeyframe &kf, int splitIndex) const {
    return SpeakerMixUtils::cumulativeWeightAtSplit(
        SpeakerMixUtils::storedWeightsToFull(toVector(kf.weights), m_speakers.size()), splitIndex);
}

double SpeakerMixEditorView::cumWeightFromItemY(double itemY) const {
    const double viewHeight = height();
    const double areaHeight = viewHeight - 2 * kPadding;
    return areaHeight > 0.0 ? (itemY - kPadding) / areaHeight : 0.0;
}

double SpeakerMixEditorView::cumWeightToItemY(double cumWeight) const {
    const double viewHeight = height();
    const double areaHeight = viewHeight - 2 * kPadding;
    return kPadding + areaHeight * cumWeight;
}

void SpeakerMixEditorView::updateHover(const QPointF &itemPos) {
    const auto hit = hitTest(itemPos);
    if (hit.keyframeIndex != m_state.hoveredKeyframeIndex ||
        hit.splitIndex != m_state.hoveredSplitIndex) {
        m_state.hoveredKeyframeIndex = hit.keyframeIndex;
        m_state.hoveredSplitIndex = hit.splitIndex;

        if (hit.keyframeIndex >= 0) {
            if (hit.splitIndex >= 0) {
                setCursor(Qt::SizeVerCursor);
                showSplitHoverToolTip();
            } else {
                setCursor(Qt::SizeHorCursor);
                hideSplitHoverToolTip();
            }
        } else {
            setCursor(Qt::ArrowCursor);
            hideSplitHoverToolTip();
        }
    } else if (hit.keyframeIndex >= 0 && hit.splitIndex >= 0 && m_state.dragSplitIndex < 0 &&
               m_tooltip) {
        m_tooltip->moveAbovePointer(m_lastPointerScreenPos);
    }
}

void SpeakerMixEditorView::showSplitHoverToolTip() {
    if (m_state.dragSplitIndex >= 0 || m_state.hoveredKeyframeIndex < 0 ||
        m_state.hoveredSplitIndex < 0)
        return;

    updateSplitToolTipContent(m_state.hoveredKeyframeIndex);
    ensureToolTip()->showAbovePointer(m_lastPointerScreenPos);
}

void SpeakerMixEditorView::hideSplitHoverToolTip() {
    if (!m_tooltip || m_state.dragSplitIndex >= 0)
        return;

    m_tooltip->setWindowOpacity(0);
    m_tooltip->hide();
}

void SpeakerMixEditorView::startIntervalSelection(const QPointF &itemPos) {
    m_state.selecting = true;
    m_state.selectionStartPos = itemPos;
    m_state.selectionRect = QRectF(itemPos.x(), 0, 0, height());
    m_state.selectedKeyframeIndices.clear();
}

void SpeakerMixEditorView::updateIntervalSelection(const QPointF &itemPos) {
    const double left = std::min(m_state.selectionStartPos.x(), itemPos.x());
    const double right = std::max(m_state.selectionStartPos.x(), itemPos.x());
    m_state.selectionRect = QRectF(left, 0, right - left, height());

    m_state.selectedKeyframeIndices.clear();

    for (int ki = 0; ki < m_keyframes.size(); ki++) {
        const double localX = tickToItemX(m_keyframes[ki].tick);
        if (localX >= left && localX <= right)
            m_state.selectedKeyframeIndices.append(ki);
    }
}

void SpeakerMixEditorView::endIntervalSelection() {
    m_state.selecting = false;
    m_state.selectionRect = QRectF();
}

void SpeakerMixEditorView::startDrag(const QPointF &scenePos) {
    m_state.dragging = false;
    m_state.dragStartScenePos = scenePos;
    m_state.dragSplitResolved = false;
    m_state.altDrag = false;

    if (m_state.selectedKeyframeIndex >= 0) {
        m_state.dragStartWeights = m_keyframes[m_state.selectedKeyframeIndex];
        m_state.dragStartTick = m_keyframes[m_state.selectedKeyframeIndex].tick;
        m_state.dragSplitIndex = m_state.selectedSplitIndex;
        if (m_state.dragSplitIndex >= 0)
            showSplitDragToolTip();
    }
}

void SpeakerMixEditorView::updateDrag(const QPointF &scenePos, Qt::KeyboardModifiers modifiers) {
    if (m_state.selectedKeyframeIndex < 0)
        return;

    const auto delta = scenePos - m_state.dragStartScenePos;
    if (!m_state.dragging) {
        if (std::abs(delta.x()) > kDragThreshold || std::abs(delta.y()) > kDragThreshold)
            m_state.dragging = true;
        else {
            updateSplitDragToolTip();
            return;
        }
    }

    const int ki = m_state.selectedKeyframeIndex;
    auto &kf = m_keyframes[ki];
    int si = m_state.dragSplitIndex;

    if (si >= 0 && !m_state.dragSplitResolved && std::abs(delta.y()) > kDragThreshold) {
        const QVector<double> dragStartFullWeights = SpeakerMixUtils::storedWeightsToFull(
            toVector(m_state.dragStartWeights.weights), m_speakers.size());
        si = SpeakerMixUtils::resolveOverlappingSplitIndex(dragStartFullWeights, si, delta.y());
        m_state.dragSplitIndex = si;
        m_state.selectedSplitIndex = si;
        m_state.dragSplitResolved = true;
    }

    if (si < 0) {
        if (m_state.dragStartTick == 0)
            return;

        const double newSceneX = m_state.dragStartScenePos.x() + delta.x();
        int newTick = static_cast<int>(newSceneX / m_pixelsPerTick);

        const int prevTick = (ki > 0) ? m_keyframes[ki - 1].tick + 1 : 1;
        const int nextTick = (ki < m_keyframes.size() - 1) ? m_keyframes[ki + 1].tick - 1
                                                           : std::numeric_limits<int>::max();
        newTick = std::clamp(newTick, prevTick, nextTick);
        kf.tick = newTick;
        return;
    }

    const bool altHeld = modifiers.testFlag(Qt::AltModifier);
    m_state.altDrag = altHeld;

    const double deltaItemY = delta.y();
    const QVector<double> dragStartFullWeights = SpeakerMixUtils::storedWeightsToFull(
        toVector(m_state.dragStartWeights.weights), m_speakers.size());

    if (altHeld) {
        const double oldCum = SpeakerMixUtils::cumulativeWeightAtSplit(dragStartFullWeights, si);
        const double newCum = SpeakerMixUtils::snapCumulativeToPercent(
            cumWeightFromItemY(cumWeightToItemY(oldCum) + deltaItemY));
        kf.weights = toList(SpeakerMixUtils::fullWeightsToStored(
            SpeakerMixUtils::proportionalDragWeights(dragStartFullWeights, si, newCum)));
    } else {
        const double oldCum = SpeakerMixUtils::cumulativeWeightAtSplit(dragStartFullWeights, si);
        const double newCum = SpeakerMixUtils::snapCumulativeToPercent(
            cumWeightFromItemY(cumWeightToItemY(oldCum) + deltaItemY));
        kf.weights = toList(SpeakerMixUtils::fullWeightsToStored(
            SpeakerMixUtils::adjacentDragWeights(dragStartFullWeights, si, newCum)));
    }

    updateSplitDragToolTip();
}

void SpeakerMixEditorView::endDrag() {
    bool changed = false;
    if (m_state.selectedKeyframeIndex >= 0 && m_state.selectedKeyframeIndex < m_keyframes.size()) {
        const auto &keyframe = m_keyframes[m_state.selectedKeyframeIndex];
        changed = keyframe.tick != m_state.dragStartWeights.tick ||
                  keyframe.weights != m_state.dragStartWeights.weights;
    }
    m_state.dragging = false;
    m_state.dragSplitIndex = -1;
    m_state.dragSplitResolved = false;
    hideSplitDragToolTip();
    if (changed)
        commit();
}

void SpeakerMixEditorView::showSplitDragToolTip() {
    updateSplitDragToolTip();
    ensureToolTip()->showAbovePointer(m_lastPointerScreenPos);
}

void SpeakerMixEditorView::updateSplitDragToolTip() {
    if (m_state.selectedKeyframeIndex < 0 || m_state.dragSplitIndex < 0 ||
        m_state.selectedKeyframeIndex >= m_keyframes.size())
        return;

    updateSplitToolTipContent(m_state.selectedKeyframeIndex);
    ensureToolTip()->moveAbovePointer(m_lastPointerScreenPos);
}

void SpeakerMixEditorView::hideSplitDragToolTip() {
    if (!m_tooltip)
        return;

    m_tooltip->setWindowOpacity(0);
    m_tooltip->hide();
    m_tooltip->deleteLater();
    m_tooltip = nullptr;
}

ToolTip *SpeakerMixEditorView::ensureToolTip() {
    if (!m_tooltip) {
        m_tooltip = new ToolTip(QString(), this);
        // A hover or drag readout must not fade in: the value under the
        // pointer changes on every move, so the fade would never settle.
        m_tooltip->setAnimationEnabled(false);
    }
    return m_tooltip;
}

void SpeakerMixEditorView::updateSplitToolTipContent(const int keyframeIndex) {
    if (keyframeIndex < 0 || keyframeIndex >= m_keyframes.size())
        return;

    const auto fullWeights = SpeakerMixUtils::storedWeightsToFull(
        toVector(m_keyframes[keyframeIndex].weights), m_speakers.size());
    const auto displayValues = SpeakerMixUtils::fullWeightsToPercentages(fullWeights);

    QStringList titleParts;
    for (int i = 0; i < m_speakers.size(); ++i)
        titleParts.append(QString("%1: %L2%").arg(m_speakers[i].name).arg(displayValues.value(i)));

    auto *tooltip = ensureToolTip();
    tooltip->setTitle(titleParts.join("\n"));
    tooltip->setMessage({});
}

void SpeakerMixEditorView::addKeyframeAt(int tick) {
    if (tick == 0)
        return;

    const auto weights = interpolateWeights(tick);
    const SpeakerMixKeyframe kf{tick, SpeakerMixUtils::fullWeightsToStored(toVector(weights))};

    auto it = std::lower_bound(m_keyframes.begin(), m_keyframes.end(), tick,
                               [](const SpeakerMixKeyframe &kf, int t) { return kf.tick < t; });
    int insertIndex = static_cast<int>(it - m_keyframes.begin());
    m_keyframes.insert(it, kf);

    m_state.selectedKeyframeIndex = insertIndex;
    m_state.selectedSplitIndex = 0;
    m_state.selectedKeyframeIndices.clear();
}

void SpeakerMixEditorView::deleteSelectedKeyframe() {
    if (!m_state.selectedKeyframeIndices.isEmpty()) {
        auto indices = m_state.selectedKeyframeIndices;
        std::sort(indices.begin(), indices.end(), std::greater<int>());
        for (int ki : indices) {
            if (ki >= 0 && ki < m_keyframes.size() && m_keyframes[ki].tick != 0)
                m_keyframes.removeAt(ki);
        }
        m_state.selectedKeyframeIndices.clear();
        m_state.selectedKeyframeIndex = -1;
        m_state.selectedSplitIndex = -1;
        return;
    }

    if (m_state.selectedKeyframeIndex < 0)
        return;

    if (m_keyframes[m_state.selectedKeyframeIndex].tick == 0)
        return;

    m_keyframes.removeAt(m_state.selectedKeyframeIndex);

    m_state.selectedKeyframeIndex = -1;
    m_state.selectedSplitIndex = -1;
}

void SpeakerMixEditorView::refreshThemeColors() {
    for (int i = 0; i < m_speakers.size(); ++i) {
        if (i >= m_committedData.sources.size())
            break;
        const auto &speaker = m_committedData.sources[i].speaker;
        const auto colors =
            SpeakerMixColorResolver::colorsForSpeaker(speaker.id(), m_referenceSpeakers, i);
        m_speakers[i].color = colors.accent;
        m_speakers[i].fillColor = colors.areaFill;
        m_speakers[i].lineColor = colors.line;
    }

    const auto *theme = ThemeManager::instance();
    m_textColor = theme->semanticColor(ThemeToken::SpeakerMixPlotBypassedText);
    m_keyframeLineColor = theme->semanticColor(ThemeToken::SpeakerMixPlotKeyframeLine);
    m_keyframeLineHoverColor = theme->semanticColor(ThemeToken::SpeakerMixPlotKeyframeLineHover);
    m_selectedDotColor = theme->semanticColor(ThemeToken::SpeakerMixPlotSelectedDot);
    m_selectionBorderColor = theme->semanticColor(ThemeToken::SpeakerMixPlotSelectionBorder);
    m_selectionFillColor = theme->semanticColor(ThemeToken::SpeakerMixPlotSelectionFill);

    update();
    emit speakerColorsChanged();
}

void SpeakerMixEditorView::syncWorkingFromCommitted() {
    m_speakers.clear();
    m_keyframes.clear();
    clearInteractionState();
    hideSplitHoverToolTip();
    hideSplitDragToolTip();

    for (int i = 0; i < m_committedData.sources.size(); ++i) {
        const auto &speaker = m_committedData.sources[i].speaker;
        QString name = speaker.displayName(UiLanguageManager::currentBcp47Candidates());
        if (name.isEmpty())
            name = speaker.id();
        const auto colors =
            SpeakerMixColorResolver::colorsForSpeaker(speaker.id(), m_referenceSpeakers, i);
        m_speakers.append({name, colors.accent, colors.areaFill, colors.line});
    }

    m_dynamicBypassed = SpeakerMixModel::isDynamicMixBypassed(m_committedData);
    m_editable = m_committedData.sources.size() >= 2 && !m_committedData.dynamicKeyframes.isEmpty();

    if (!m_committedData.dynamicKeyframes.isEmpty()) {
        m_keyframes = m_committedData.dynamicKeyframes;
    } else if (m_committedData.sources.size() >= 2 && !m_committedData.fixedWeights.isEmpty()) {
        m_keyframes.append({0, m_committedData.fixedWeights, 0});
    }

    setAcceptedMouseButtons(m_editable ? Qt::LeftButton : Qt::NoButton);
    update();
}

void SpeakerMixEditorView::clearInteractionState() {
    m_state = {};
}
