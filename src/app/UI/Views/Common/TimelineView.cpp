#include "TimelineView.h"
#include <lite/Support/ObjectContext.h>

#include <QPainter>
#include <numbers>
#include <QWheelEvent>

#include "Controller/PlaybackController.h"
#include "Utils/FontManager.h"
#include <lite/ProjectModel/AppModel/LoopSettings.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/Utils/PhonemeHeadLayout.h>
#include "Model/AppOptions/AppOptions.h"
#include <lite/GUI/Utils/TextPixmapCache.h>
#include <lite/MusicBase/TimelineSnapUtils.h>

namespace {

    QColor blendColor(const QColor &from, const QColor &to, double ratio) {
        if (ratio < 0)
            ratio = 0;
        else if (ratio > 1)
            ratio = 1;
        return {static_cast<int>(from.red() + (to.red() - from.red()) * ratio),
                static_cast<int>(from.green() + (to.green() - from.green()) * ratio),
                static_cast<int>(from.blue() + (to.blue() - from.blue()) * ratio)};
    }

} // namespace

TimelineView::TimelineView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("TimelineView");
    setMouseTracking(true);
    const auto applyTimeline = [this] {
        setTimeline(appModel->timeline());
        update();
    };
    applyTimeline();

    m_pieceUpdateThrottle.setSingleShot(true);
    m_pieceUpdateThrottle.setInterval(16);
    connect(&m_pieceUpdateThrottle, &QTimer::timeout, this, qOverload<>(&QWidget::update));

    m_pulseTimer.setInterval(16);
    m_pulseTimer.setSingleShot(false);
    connect(&m_pulseTimer, &QTimer::timeout, this, qOverload<>(&QWidget::update));

    connect(this, &TimelineView::setLastPositionTriggered, playbackController, [=](double tick) {
        playbackController->setLastPosition(tick);
        playbackController->setPosition(tick);
    });
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            &TimelineView::setPosition);
    connect(appModel, &AppModel::modelChanged, this, applyTimeline);
    connect(appModel, &AppModel::timelineChanged, this, applyTimeline);
    connect(appStatus, &AppStatus::loopSettingsChanged, this, &TimelineView::onLoopSettingsChanged);
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::DeveloperOptions)
                                   update();
                           });
}

void TimelineView::setCanEditLoop(bool canEdit) {
    m_canEditLoop = canEdit;
}

void TimelineView::setTimeRange(double startTick, double endTick) {
    m_startTick = startTick;
    m_endTick = endTick;
    update();
}

void TimelineView::setPosition(double tick) {
    const auto oldX = tickToX(m_position);
    m_position = tick;
    const auto newX = tickToX(m_position);
    const auto playheadRect = [this](const double x) {
        return QRectF(x - 8, height() - 14, 16, 14).toAlignedRect();
    };
    update(playheadRect(oldX));
    if (qRound(oldX) != qRound(newX))
        update(playheadRect(newX));
}

void TimelineView::setQuantize(int quantize) {
    ITimelinePainter::setQuantize(quantize);
    update();
}

void TimelineView::setDataContext(SingingClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    if (!clip) {
        onPiecesChanged({});
    } else {
        onPiecesChanged(clip->pieces());
        connect(clip, &SingingClip::piecesChanged, this, &TimelineView::onPiecesChanged);
        connect(clip, &SingingClip::noteInferenceErrorsChanged, this, qOverload<>(&QWidget::update));
        m_pieces = clip->pieces();
    }
    m_clip = clip;
    update();
}

void TimelineView::paintEvent(QPaintEvent *event) {
    QWidget::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Draw background

    // Draw loop background first (under everything)
    drawLoopBackground(&painter);

    // Draw graduates
    drawTimeline(&painter, m_startTick, m_endTick, rect().width());

    // Draw Pieces
    if (m_clip)
        drawPieces(&painter);

    // Draw loop markers (on top)
    drawLoopMarkers(&painter);

    // Draw playback indicator
    auto penWidth = 2.0;
    auto color = m_playheadColor;
    QPen pen;
    pen.setWidthF(penWidth);
    pen.setColor(color);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);
    painter.setBrush(color);

    auto centerX = tickToX(m_position);
    double w = 12;
    double h = 1.73205 * w / 2;
    auto marginTop = rect().height() - h - penWidth;
    auto p1 = QPointF(centerX - w / 2, marginTop);
    auto p2 = QPointF(centerX + w / 2, marginTop);
    auto p3 = QPointF(centerX, marginTop + h);
    QPointF points[3]{p1, p2, p3};
    painter.drawPolygon(points, 3);
    updatePulseTimer();
}

namespace {
    // Returns by value: TextPixmapCache::get() returns a temporary, and
    // QPixmap is implicitly shared, so the copy is cheap.
    QPixmap cachedTextPixmap(const QString &text, const QFont &font, const QColor &color,
                             const qreal devicePixelRatio) {
        const auto key = TextPixmapCache::Key{
            .text = text, .font = font, .color = color, .devicePixelRatio = devicePixelRatio};
        const auto cache = TextPixmapCache::instance();
        if (!cache->contains(key)) {
            const QFontMetrics fontMetrics(font);
            const QSize textSize = fontMetrics.size(Qt::TextSingleLine, text);
            QPixmap pixmap(textSize * devicePixelRatio);
            pixmap.setDevicePixelRatio(devicePixelRatio);
            pixmap.fill(Qt::transparent);
            QPainter cachePainter(&pixmap);
            cachePainter.setFont(font);
            cachePainter.setPen(color);
            cachePainter.drawText(pixmap.rect(), text);
            cache->insert(key, pixmap);
        }
        return cache->get(key);
    }
} // namespace

void TimelineView::drawBar(QPainter *painter, int tick, int bar) {
    QPen pen;
    auto x = tickToX(tick);
    pen.setColor(m_barScaleColor);
    painter->setPen(pen);
    const auto text = bar > 0 ? QString::number(bar) : QString::number(bar - 1);

    auto font = FontManager::instance().musicUIFont(13);
    auto devicePixelRatio = painter->device()->devicePixelRatio();
    const auto pixmap = cachedTextPixmap(text, font, m_barScaleColor, devicePixelRatio);
    const QRectF textRect(x + m_textPaddingLeft, m_loopRegionHeight, pixmap.width(),
                          pixmap.height());
    painter->drawPixmap(textRect.topLeft(), pixmap);

    pen.setColor(m_barTickColor);
    painter->setPen(pen);
    auto y1 = rect().height() - 24;
    auto y2 = rect().height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineView::drawBeat(QPainter *painter, int tick, int bar, int beat) {
    QPen pen;
    auto x = tickToX(tick);
    pen.setColor(m_beatScaleColor);
    painter->setPen(pen);
    if (beat > 0) {
        const auto text = QString::number(beat);
        auto font = FontManager::instance().musicUIFont(13);
        auto color = m_beatScaleColor;
        auto devicePixelRatio = painter->device()->devicePixelRatio();
        auto key = TextPixmapCache::Key{
            .text = text, .font = font, .color = color, .devicePixelRatio = devicePixelRatio};
        auto cache = TextPixmapCache::instance();
        if (!cache->contains(key)) {
            const QFontMetrics fontMetrics(font);
            const QSize textSize = fontMetrics.size(Qt::TextSingleLine, text);
            QPixmap pixmap(textSize * devicePixelRatio);
            pixmap.setDevicePixelRatio(devicePixelRatio);
            pixmap.fill(Qt::transparent);
            QPainter cachePainter(&pixmap);
            cachePainter.setFont(font);
            cachePainter.setPen(color);
            cachePainter.drawText(pixmap.rect(), text);
            cache->insert(key, pixmap);
        }
        const auto &pixmap = cache->get(key);
        const QRectF textRect(x + m_textPaddingLeft, m_loopRegionHeight, pixmap.width(),
                              pixmap.height());
        painter->drawPixmap(textRect.topLeft(), pixmap);
    }

    pen.setColor(m_beatTickColor);
    painter->setPen(pen);
    auto y1 = rect().height() - 16;
    auto y2 = rect().height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineView::drawSubdivision(QPainter *painter, int tick, int level, int levelCount) {
    const double ratio = levelCount > 1 ? static_cast<double>(level) / (levelCount - 1) : 0.0;
    QPen pen;
    auto x = tickToX(tick);
    pen.setColor(blendColor(m_subdivisionFromColor, m_subdivisionToColor, ratio));
    painter->setPen(pen);
    constexpr int strongestLineHeight = 12;
    constexpr int weakestLineHeight = 6;
    const int lineHeight =
        strongestLineHeight - qRound((strongestLineHeight - weakestLineHeight) * ratio);
    auto y1 = rect().height() - lineHeight;
    auto y2 = rect().height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineView::wheelEvent(QWheelEvent *event) {
    emit wheelHorScale(event);
    event->accept();
}

void TimelineView::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const auto loopSettings = appStatus->loopSettings.get();
        if (loopSettings.enabled && m_canEditLoop) {
            m_loopDragMode = hitTestLoop(event->pos());
            if (m_loopDragMode != None) {
                if (!playbackController->beginLoopSettingsEdit()) {
                    m_loopDragMode = None;
                    event->ignore();
                    return;
                }
                m_loopDragStartTick = loopSettings.start;
                m_loopDragStartPos = static_cast<int>(xToTick(event->pos().x()));
                // Change cursor to closed hand when dragging
                if (m_loopDragMode == DragBody) {
                    setCursor(Qt::ClosedHandCursor);
                }
                event->accept();
                return;
            }
        }
        emit setLastPositionTriggered(xToTick(event->position().x()));
    }
    event->ignore();
}

void TimelineView::mouseMoveEvent(QMouseEvent *event) {
    if (m_loopDragMode != None && m_canEditLoop) {
        auto loopSettings = appStatus->loopSettings.get();
        const bool noSnap = event->modifiers() & Qt::AltModifier;
        const int mouseTick = static_cast<int>(xToTick(event->pos().x()));
        const int quantizeInterval =
            noSnap ? 1
                   : logicalGridStepForScale(
                         rect().width() > 0 ? (m_endTick - m_startTick) / rect().width() : 0,
                         mouseTick);
        const int currentTick =
            TimelineSnapUtils::snapNearest(mouseTick, quantizeInterval, timeline());
        const int deltaTick = currentTick - m_loopDragStartPos;

        if (m_loopDragMode == DragStart) {
            int newStart = qMax(0, TimelineSnapUtils::snapNearest(m_loopDragStartTick + deltaTick,
                                                                  quantizeInterval, timeline()));
            int newLength = loopSettings.length - (newStart - loopSettings.start);
            if (newLength >= quantizeInterval) {
                loopSettings.start = newStart;
                loopSettings.length = newLength;
            }
        } else if (m_loopDragMode == DragEnd) {
            // Calculate desired end position and snap it to grid
            int desiredEnd = loopSettings.start + loopSettings.length + deltaTick;
            int snappedEnd =
                TimelineSnapUtils::snapNearest(desiredEnd, quantizeInterval, timeline());
            int newLength = qMax(quantizeInterval, snappedEnd - loopSettings.start);
            loopSettings.length = newLength;
            m_loopDragStartPos = currentTick;
        } else if (m_loopDragMode == DragBody) {
            int newStart = qMax(0, TimelineSnapUtils::snapNearest(m_loopDragStartTick + deltaTick,
                                                                  quantizeInterval, timeline()));
            loopSettings.start = newStart;
        }
        playbackController->previewLoopSettings(loopSettings);
        event->accept();
        return;
    }

    updateCursor(event->pos());

    if (event->buttons() & Qt::LeftButton) {
        emit setLastPositionTriggered(xToTick(event->position().x()));
    }
    QWidget::mouseMoveEvent(event);
}

void TimelineView::mouseReleaseEvent(QMouseEvent *event) {
    if (m_loopDragMode != None) {
        const auto loopSettings = appStatus->loopSettings.get();
        playbackController->commitLoopSettingsEdit(loopSettings);
        m_loopDragMode = None;
        updateCursor(event->pos());
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void TimelineView::leaveEvent(QEvent *event) {
    setCursor(Qt::ArrowCursor);
    QWidget::leaveEvent(event);
}

void TimelineView::onPiecesChanged(const QList<InferPiece *> &pieces) {
    for (const auto piece : m_pieces) {
        disconnect(piece, nullptr, this, nullptr);
    }
    m_previousStatus.clear();
    m_transitions.clear();
    for (const auto piece : pieces) {
        m_previousStatus[piece->id()] = piece->acousticInferStatus;
        connect(piece, &InferPiece::statusChanged, this, [this, piece](InferStatus /*newStatus*/) {
            const InferStatus oldStatus = m_previousStatus.value(piece->id(), Pending);
            m_previousStatus[piece->id()] = piece->acousticInferStatus;
            if (!m_pulseTimer.isActive()) {
                m_pulseElapsed.start();
                m_pulseTimer.start();
            }
            startTransition(piece, oldStatus);
            if (!m_pieceUpdateThrottle.isActive())
                m_pieceUpdateThrottle.start();
        });
        connect(piece, &InferPiece::stateChanged, this, [this] {
            if (!m_pieceUpdateThrottle.isActive())
                m_pieceUpdateThrottle.start();
        });
    }
    m_pieces = pieces;
    updatePulseTimer();
    update();
}

void TimelineView::onLoopSettingsChanged(const LoopSettings &settings) {
    Q_UNUSED(settings)
    update();
}

void TimelineView::drawPieces(QPainter *painter) const {
    for (const auto &piece : m_clip->pieces()) {
        drawPiece(painter, piece);
    }

    // Phrases skipped by segmentation never get a piece and would leave the
    // silent range unmarked; draw their extent in the failed color instead
    const auto &skipped = m_clip->skippedPhraseRanges();
    if (skipped.isEmpty())
        return;
    auto penWidth = 2;
    auto y = rect().height() - penWidth / 2;
    QPen pen;
    pen.setWidthF(penWidth);
    pen.setCapStyle(Qt::RoundCap);
    pen.setColor(m_piecesColors[Failed]);
    painter->setPen(pen);
    for (const auto &[startTick, endTick] : skipped) {
        if (endTick <= startTick)
            continue;
        painter->drawLine(tickToX(startTick + m_clip->start()), y,
                          tickToX(endTick + m_clip->start()), y);
    }
}

void TimelineView::drawPiece(QPainter *painter, const InferPiece *piece) const {
    auto penWidth = 2;
    auto y = rect().height() - penWidth / 2;
    QPen pen;
    pen.setWidthF(penWidth);
    pen.setCapStyle(Qt::RoundCap);
    painter->setBrush(Qt::NoBrush);

    // Compute target color based on status
    QColor targetColor;
    if (piece->acousticInferStatus == Running && m_pulseTimer.isActive()) {
        constexpr double kPulsePeriod = 1.3;
        constexpr double kPulseFrequency = 1.0 / kPulsePeriod;
        const double elapsed = m_pulseElapsed.elapsed();
        const double phase = elapsed / 1000.0 * kPulseFrequency * 2.0 * std::numbers::pi;
        const double t = 0.5 + 0.5 * std::sin(phase);
        targetColor = blendColor(m_piecesColors[1], m_runningColorHigh, t);
    } else {
        targetColor = m_piecesColors[piece->acousticInferStatus];
    }

    // Apply active color transition
    auto it = m_transitions.find(piece->id());
    if (it != m_transitions.end()) {
        const qint64 elapsed = m_pulseElapsed.elapsed() - it->startTime;
        if (elapsed >= it->duration) {
            m_transitions.erase(it);
        } else {
            const double progress =
                1.0 - std::pow(1.0 - static_cast<double>(elapsed) / it->duration, 3);
            targetColor = blendColor(it->fromColor, targetColor, progress);
        }
    }

    pen.setColor(targetColor);
    painter->setPen(pen);
    auto pieceStartX = tickToX(piece->localStartTick(appModel->timeline()) + m_clip->start());
    auto pieceEndX = tickToX(piece->localEndTick(appModel->timeline()) + m_clip->start());
    painter->drawLine(pieceStartX, y, pieceEndX, y);

    if (appOptions->developer()->showTimelineDebugInfo)
        drawPieceDebugOverlay(painter, piece);
}

void TimelineView::drawPieceDebugOverlay(QPainter *painter, const InferPiece *piece) const {
    auto y = rect().height() - 1;
    auto pieceStartX = tickToX(piece->localStartTick(appModel->timeline()) + m_clip->start());
    auto pieceEndX = tickToX(piece->localEndTick(appModel->timeline()) + m_clip->start());

    // Piece IDs and state names are stable inference identifiers shown only in developer mode.
    auto stateText = "#" + QString::number(piece->id()) + " " + piece->state.get();
    painter->drawText(QPointF(pieceStartX, y - 4), stateText);

    // For debugging
    auto firstNoteStartTick = piece->notes.first()->localStart() + m_clip->start();
    auto firstNoteStartX = tickToX(firstNoteStartTick);

    const auto headX = tickToX(piece->phonemeHeadLayout().earliestAllowedStartTick(
        appModel->timeline(), firstNoteStartTick));

    auto lastNoteEndTick =
        piece->notes.last()->localStart() + piece->notes.last()->length() + m_clip->start();
    auto lastNoteEndX = tickToX(lastNoteEndTick);

    // Draw head available range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(92, 206, 219, 64));
    painter->drawRect(QRectF(headX, 0, pieceStartX - headX, rect().height()));

    painter->setPen(QColor(92, 206, 219));
    painter->drawLine(headX, 0, headX, rect().height());

    // Draw padding start range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(222, 164, 224, 64));
    painter->drawRect(QRectF(pieceStartX, 0, firstNoteStartX - pieceStartX, rect().height()));

    painter->setPen(QColor(222, 164, 224));
    painter->drawLine(pieceStartX, 0, pieceStartX, rect().height());

    // Draw notes range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(155, 186, 255, 64));
    painter->drawRect(QRectF(firstNoteStartX, 0, lastNoteEndX - firstNoteStartX, rect().height()));

    painter->setPen(QColor(155, 186, 255));
    painter->drawLine(firstNoteStartX, 0, firstNoteStartX, rect().height());
    painter->drawLine(lastNoteEndX, 0, lastNoteEndX, rect().height());

    // Draw padding end range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(184, 196, 116, 64));
    painter->drawRect(QRectF(lastNoteEndX, 0, pieceEndX - lastNoteEndX, rect().height()));

    painter->setPen(QColor(184, 196, 116));
    painter->drawLine(pieceEndX, 0, pieceEndX, rect().height());
}

double TimelineView::tickToX(double tick) const {
    if (m_endTick <= m_startTick)
        return 0;
    return width() * ((tick - m_startTick) / (m_endTick - m_startTick));
}

double TimelineView::xToTick(double x) const {
    if (width() <= 0)
        return m_startTick;
    auto tick = 1.0 * x / rect().width() * (m_endTick - m_startTick) + m_startTick;
    if (tick < 0)
        tick = 0;
    return tick;
}

void TimelineView::drawLoopRegion(QPainter *painter) const {
    drawLoopBackground(painter);
    drawLoopMarkers(painter);
}

void TimelineView::drawLoopBackground(QPainter *painter) const {
    const auto loopSettings = appStatus->loopSettings.get();
    // Only draw background when enabled
    if (!loopSettings.enabled || loopSettings.length <= 0)
        return;

    const double startX = tickToX(loopSettings.start);
    const double endX = tickToX(loopSettings.end());

    // Draw semi-transparent background for the entire loop region
    QColor bgColor = m_loopMarkerColor;
    bgColor.setAlpha(32); // Semi-transparent
    painter->setPen(Qt::NoPen);
    painter->setBrush(bgColor);
    painter->drawRect(QRectF(startX, 0, endX - startX, rect().height()));
}

void TimelineView::drawLoopMarkers(QPainter *painter) const {
    const auto loopSettings = appStatus->loopSettings.get();
    // Show loop markers if there's data, even when disabled
    if (loopSettings.length <= 0)
        return;

    const double startX = tickToX(loopSettings.start);
    const double endX = tickToX(loopSettings.end());
    const double triangleSize = m_loopRegionHeight;
    const double lineHeight = 4;

    // Loop region color - gray when disabled, blue when enabled
    const QColor loopColor = loopSettings.enabled ? m_loopMarkerColor : m_loopMarkerDisabledColor;

    painter->setPen(Qt::NoPen);
    painter->setBrush(loopColor);

    // Draw as a single polygon to avoid seams
    // The shape consists of left triangle + top line + right triangle
    // Calculate intersection points where triangle slopes meet the line height

    // For left triangle slope: from (startX + triangleSize, 0) to (startX, triangleSize)
    // At y = lineHeight, x = startX + triangleSize - lineHeight
    double leftIntersectX = startX + triangleSize - lineHeight;

    // For right triangle slope: from (endX, triangleSize) to (endX - triangleSize, 0)
    // At y = lineHeight, x = endX - triangleSize + lineHeight
    double rightIntersectX = endX - triangleSize + lineHeight;

    QPolygonF loopPolygon;
    // Draw clockwise from top-left
    loopPolygon << QPointF(startX, 0)                   // Top left corner
                << QPointF(endX, 0)                     // Top right corner
                << QPointF(endX, triangleSize)          // Right triangle bottom tip
                << QPointF(rightIntersectX, lineHeight) // Right slope meets line
                << QPointF(leftIntersectX, lineHeight)  // Left slope meets line
                << QPointF(startX, triangleSize);       // Left triangle bottom tip

    painter->drawPolygon(loopPolygon);
}

TimelineView::LoopDragMode TimelineView::hitTestLoop(const QPoint &pos) const {
    const auto loopSettings = appStatus->loopSettings.get();
    if (!loopSettings.enabled)
        return None;

    const double startX = tickToX(loopSettings.start);
    const double endX = tickToX(loopSettings.end());

    // Check if in loop region vertical area
    if (pos.y() > m_loopRegionHeight + 4)
        return None;

    // Check start handle
    if (pos.x() >= startX - 2 && pos.x() <= startX + m_loopHandleWidth + 2)
        return DragStart;

    // Check end handle
    if (pos.x() >= endX - m_loopHandleWidth - 2 && pos.x() <= endX + 2)
        return DragEnd;

    // Check body
    if (pos.x() > startX + m_loopHandleWidth && pos.x() < endX - m_loopHandleWidth)
        return DragBody;

    return None;
}

void TimelineView::updateCursor(const QPoint &pos) {
    if (!m_canEditLoop) {
        setCursor(Qt::ArrowCursor);
        return;
    }

    const auto mode = hitTestLoop(pos);
    switch (mode) {
        case DragStart:
        case DragEnd:
            setCursor(Qt::SizeHorCursor);
            break;
        case DragBody:
            setCursor(Qt::OpenHandCursor);
            break;
        default:
            setCursor(Qt::ArrowCursor);
            break;
    }
}

QColor TimelineView::playheadColor() const {
    return m_playheadColor;
}

void TimelineView::setPlayheadColor(const QColor &color) {
    if (m_playheadColor == color)
        return;
    m_playheadColor = color;
    update();
}

QColor TimelineView::barScaleColor() const {
    return m_barScaleColor;
}

void TimelineView::setBarScaleColor(const QColor &color) {
    if (m_barScaleColor == color)
        return;
    m_barScaleColor = color;
    update();
}

QColor TimelineView::barTickColor() const {
    return m_barTickColor;
}

void TimelineView::setBarTickColor(const QColor &color) {
    if (m_barTickColor == color)
        return;
    m_barTickColor = color;
    update();
}

QColor TimelineView::beatScaleColor() const {
    return m_beatScaleColor;
}

void TimelineView::setBeatScaleColor(const QColor &color) {
    if (m_beatScaleColor == color)
        return;
    m_beatScaleColor = color;
    update();
}

QColor TimelineView::beatTickColor() const {
    return m_beatTickColor;
}

void TimelineView::setBeatTickColor(const QColor &color) {
    if (m_beatTickColor == color)
        return;
    m_beatTickColor = color;
    update();
}

QColor TimelineView::subdivisionFromColor() const {
    return m_subdivisionFromColor;
}

void TimelineView::setSubdivisionFromColor(const QColor &color) {
    if (m_subdivisionFromColor == color)
        return;
    m_subdivisionFromColor = color;
    update();
}

QColor TimelineView::subdivisionToColor() const {
    return m_subdivisionToColor;
}

void TimelineView::setSubdivisionToColor(const QColor &color) {
    if (m_subdivisionToColor == color)
        return;
    m_subdivisionToColor = color;
    update();
}

QColor TimelineView::loopMarkerColor() const {
    return m_loopMarkerColor;
}

void TimelineView::setLoopMarkerColor(const QColor &color) {
    if (m_loopMarkerColor == color)
        return;
    m_loopMarkerColor = color;
    update();
}

QColor TimelineView::loopMarkerDisabledColor() const {
    return m_loopMarkerDisabledColor;
}

void TimelineView::setLoopMarkerDisabledColor(const QColor &color) {
    if (m_loopMarkerDisabledColor == color)
        return;
    m_loopMarkerDisabledColor = color;
    update();
}

QColor TimelineView::piecePendingColor() const {
    return m_piecesColors[0];
}

void TimelineView::setPiecePendingColor(const QColor &color) {
    if (m_piecesColors[0] == color)
        return;
    m_piecesColors[0] = color;
    update();
}

QColor TimelineView::pieceRunningColor() const {
    return m_piecesColors[1];
}

void TimelineView::setPieceRunningColor(const QColor &color) {
    if (m_piecesColors[1] == color)
        return;
    m_piecesColors[1] = color;
    update();
}

QColor TimelineView::pieceSuccessColor() const {
    return m_piecesColors[2];
}

void TimelineView::setPieceSuccessColor(const QColor &color) {
    if (m_piecesColors[2] == color)
        return;
    m_piecesColors[2] = color;
    update();
}

QColor TimelineView::pieceFailedColor() const {
    return m_piecesColors[3];
}

void TimelineView::setPieceFailedColor(const QColor &color) {
    if (m_piecesColors[3] == color)
        return;
    m_piecesColors[3] = color;
    update();
}

void TimelineView::updatePulseTimer() {
    bool hasRunning = false;
    for (const auto &piece : m_pieces) {
        if (piece->acousticInferStatus == Running) {
            hasRunning = true;
            break;
        }
    }
    const bool needsAnimation = hasRunning || !m_transitions.isEmpty();
    if (needsAnimation && !m_pulseTimer.isActive()) {
        m_pulseElapsed.start();
        m_pulseTimer.start();
    } else if (!needsAnimation && m_pulseTimer.isActive()) {
        m_pulseTimer.stop();
    }
}

void TimelineView::startTransition(InferPiece *piece, InferStatus oldStatus) {
    QColor fromColor;
    if (oldStatus == Running) {
        constexpr double kPulsePeriod = 1.3;
        constexpr double kPulseFrequency = 1.0 / kPulsePeriod;
        const double elapsed = m_pulseElapsed.elapsed();
        const double phase = elapsed / 1000.0 * kPulseFrequency * 2.0 * std::numbers::pi;
        const double t = 0.5 + 0.5 * std::sin(phase);
        fromColor = blendColor(m_piecesColors[1], m_runningColorHigh, t);
    } else {
        fromColor = m_piecesColors[oldStatus];
    }
    m_transitions[piece->id()] = {fromColor, m_pulseElapsed.elapsed(), 200};
}

QColor TimelineView::pieceRunningColorHigh() const {
    return m_runningColorHigh;
}

void TimelineView::setPieceRunningColorHigh(const QColor &color) {
    if (m_runningColorHigh == color)
        return;
    m_runningColorHigh = color;
    update();
}
