#include "TimelineItem.h"
#include <lite/Support/ObjectContext.h>

#include <QPainter>
#include <QHoverEvent>
#include <QQuickWindow>
#include <QSGImageNode>
#include <algorithm>
#include <cmath>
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
#include <lite/GUI/Theme/ThemeManager.h>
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

    // Rasterize subpixel positions once. Seeking only selects an atlas tile and moves its quad.
    constexpr int phaseColumns = 16;
    constexpr int phaseCount = phaseColumns * phaseColumns;

    class TimelineNode final : public QSGNode {
    public:
        explicit TimelineNode(QQuickWindow *window)
            : ruler(window->createImageNode()), marker(window->createImageNode()) {
            ruler->setOwnsTexture(true);
            marker->setOwnsTexture(true);
            ruler->setFiltering(QSGTexture::Nearest);
            marker->setFiltering(QSGTexture::Nearest);
            appendChildNode(ruler);
            appendChildNode(marker);
        }

        bool syncRuler(QQuickWindow *window, const QImage &image, const QRectF &rect) {
            if (rulerKey != image.cacheKey()) {
                auto *texture = window->createTextureFromImage(image);
                if (!texture)
                    return false;
                ruler->setTexture(texture);
                rulerKey = image.cacheKey();
            }
            ruler->setRect(rect);
            return true;
        }

        bool syncMarker(QQuickWindow *window, const QImage &image, const QRectF &rect,
                        double centerX, const QPointF &phaseOffset, const QColor &color) {
            const auto dpr = image.devicePixelRatio();
            const auto bottomPx = rect.height() * dpr + phaseOffset.y();
            const auto bottomPhase = bottomPx - std::floor(bottomPx);
            const int halfWidth = qCeil(8 * dpr) + 1;
            const int ascent = qCeil(14 * dpr) + 1;
            const QSize tile(halfWidth * 2 + 2, ascent + 2);
            if (!marker->texture() || markerDpr != dpr || markerColor != color ||
                markerBottomPhase != bottomPhase) {
                QImage atlas(tile * phaseColumns, QImage::Format_ARGB32_Premultiplied);
                atlas.fill(Qt::transparent);
                QPainter painter(&atlas);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QPen(color, 2 * dpr, Qt::SolidLine, Qt::RoundCap));
                painter.setBrush(color);
                for (int phase = 0; phase < phaseCount; ++phase) {
                    const qreal x = (phase % phaseColumns) * tile.width() + halfWidth +
                                    qreal(phase) / phaseCount;
                    const qreal tip =
                        (phase / phaseColumns) * tile.height() + ascent + bottomPhase - 2 * dpr;
                    const qreal top = tip - 1.73205 * 6 * dpr;
                    const QPointF points[] = {
                        {x - 6 * dpr, top},
                        {x + 6 * dpr, top},
                        {x,           tip}
                    };
                    painter.drawPolygon(points, 3);
                }
                painter.end();
                auto *texture = window->createTextureFromImage(atlas);
                if (!texture)
                    return false;
                marker->setTexture(texture);
                markerDpr = dpr;
                markerColor = color;
                markerBottomPhase = bottomPhase;
            }

            if (centerX < -8 || centerX > rect.width() + 8) {
                marker->setRect({});
                return true;
            }
            const auto x = centerX * dpr + phaseOffset.x();
            const auto pixelX = std::floor(x);
            const int phase = qBound(0, qFloor((x - pixelX) * phaseCount), phaseCount - 1);
            marker->setSourceRect((phase % phaseColumns) * tile.width(),
                                  (phase / phaseColumns) * tile.height(), tile.width(),
                                  tile.height());
            // The image fills the rounded framebuffer even at fractional screen scale.
            const auto sx = rect.width() / image.width();
            const auto sy = rect.height() / image.height();
            marker->setRect(rect.x() + (pixelX - halfWidth) * sx,
                            rect.y() + (std::floor(bottomPx) - ascent) * sy, tile.width() * sx,
                            tile.height() * sy);
            return true;
        }

    private:
        QSGImageNode *const ruler;
        QSGImageNode *const marker;
        qint64 rulerKey = 0;
        qreal markerDpr = 0;
        qreal markerBottomPhase = 0;
        QColor markerColor;
    };
} // namespace

TimelineItem::TimelineItem(QQuickItem *parent, ThemeSource theme)
    : QQuickItem(parent), m_context(SingletonRegistry::current()) {
    ObjectContext::bind(this);
    setFlag(ItemHasContents);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    const auto applyTimeline = [this] {
        setTimeline(appModel->timeline());
        requestRuler();
    };
    applyTimeline();
    if (theme == ThemeSource::ApplicationPalette) {
        applyTheme();
        ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                               &TimelineItem::applyTheme);
    }

    m_pieceUpdateThrottle.setSingleShot(true);
    m_pieceUpdateThrottle.setInterval(16);
    connect(&m_pieceUpdateThrottle, &QTimer::timeout, this, &TimelineItem::requestRuler);
    m_pulseTimer.setInterval(16);
    connect(&m_pulseTimer, &QTimer::timeout, this, [this] {
        const auto now = m_pulseElapsed.elapsed();
        m_transitions.removeIf([now](QMap<int, PieceColorTransition>::iterator it) {
            return now - it.value().startTime >= PieceColorTransition::duration;
        });
        requestRuler();
        updatePulseTimer();
    });

    ObjectContext::connect(this, &TimelineItem::setLastPositionTriggered, playbackController,
                           [](double tick) {
                               playbackController->setLastPosition(tick);
                               playbackController->setPosition(tick);
                           });
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            &TimelineItem::setPlaybackPosition);
    ObjectContext::connect(appModel, &AppModel::modelChanged, this, applyTimeline);
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this, applyTimeline);
    connect(appStatus, &AppStatus::loopSettingsChanged, this, &TimelineItem::requestRuler);
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::DeveloperOptions)
                                   requestRuler();
                           });
}

TimelineItem::~TimelineItem() {
    cancelLoopDrag();
}

void TimelineItem::applyTheme() {
    const auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &target, const QString &token) {
        const auto color = theme->semanticColor(token);
        if (color.isValid())
            target = color;
    };
    load(m_playheadColor, QStringLiteral("editor.playhead"));
    m_barScaleColor = m_playheadColor;
    load(m_barTickColor, QStringLiteral("timeline.ruler.barTick"));
    load(m_beatScaleColor, QStringLiteral("timeline.ruler.beatScale"));
    load(m_beatTickColor, QStringLiteral("timeline.ruler.beatTick"));
    load(m_subdivisionFromColor, QStringLiteral("timeline.ruler.subdivisionFrom"));
    load(m_subdivisionToColor, QStringLiteral("timeline.ruler.subdivisionTo"));
    load(m_loopMarkerColor, QStringLiteral("editor.loop"));
    load(m_loopMarkerDisabledColor, QStringLiteral("editor.loopDisabled"));
    load(m_piecesColors[Pending], QStringLiteral("timeline.task.pending"));
    load(m_piecesColors[Running], QStringLiteral("timeline.task.runningLow"));
    load(m_runningColorHigh, QStringLiteral("timeline.task.runningHigh"));
    load(m_piecesColors[Success], QStringLiteral("timeline.task.success"));
    load(m_piecesColors[Failed], QStringLiteral("timeline.task.failed"));
    requestRuler();
}

void TimelineItem::setCanEditLoop(bool canEdit) {
    if (!canEdit)
        cancelLoopDrag();
    m_canEditLoop = canEdit;
}

void TimelineItem::setTimeRange(double startTick, double endTick) {
    if (!std::isfinite(startTick) || !std::isfinite(endTick) ||
        (m_startTick == startTick && m_endTick == endTick))
        return;
    m_startTick = startTick;
    m_endTick = endTick;
    requestRuler();
}

void TimelineItem::setPlaybackPosition(double tick) {
    if (std::isfinite(tick) && m_position != tick) {
        m_position = tick;
        update();
    }
}

void TimelineItem::setRasterOrigin(const QPointF &windowOrigin) {
    if (m_windowOrigin != windowOrigin) {
        m_windowOrigin = windowOrigin;
        requestRuler();
    }
}

void TimelineItem::setQuantize(int quantize) {
    ITimelinePainter::setQuantize(quantize);
    requestRuler();
}

void TimelineItem::setDataContext(SingingClip *clip) {
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    m_clip = clip;
    if (clip) {
        connect(clip, &SingingClip::piecesChanged, this, &TimelineItem::onPiecesChanged);
        connect(clip, &SingingClip::noteInferenceErrorsChanged, this, &TimelineItem::requestRuler);
        connect(clip, &QObject::destroyed, this, [this] { onPiecesChanged({}); });
    }
    onPiecesChanged(clip ? clip->pieces() : QList<InferPiece *>{});
}

void TimelineItem::requestRuler() {
    polish();
    update();
}

void TimelineItem::setBackgroundProvider(std::function<QImage()> provider) {
    m_background = std::move(provider);
    requestRuler();
}

void TimelineItem::updatePolish() {
    if (!window())
        return;
    const SingletonRegistry::Scope scope(m_context);
    const auto dpr = window()->effectiveDevicePixelRatio();
    const auto scenePixels = mapToScene(QPointF()) * dpr;
    const auto windowPixels = m_windowOrigin * dpr + scenePixels;
    // Rasterize in the window's pixel phase, then display texels on the scene's pixel grid.
    m_devicePhase = windowPixels - QPointF(windowPixels.toPoint());
    m_textureOffset = (QPointF(scenePixels.toPoint()) - scenePixels) / dpr;
    const auto pixels = (size() * dpr).toSize();
    const auto background = m_background ? m_background() : QImage{};
    if (!background.isNull() && background.size() == pixels)
        m_ruler = background;
    else {
        if (m_ruler.size() != pixels || m_ruler.format() != QImage::Format_ARGB32_Premultiplied)
            m_ruler = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        m_ruler.setDevicePixelRatio(dpr);
        m_ruler.fill(Qt::transparent);
    }
    if (m_ruler.isNull())
        return;

    // The model and pixmap cache belong to the document's GUI thread.
    QPainter painter(&m_ruler);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(m_devicePhase / dpr);
    drawLoopBackground(&painter);
    drawTimeline(&painter, m_startTick, m_endTick, width());
    if (m_clip)
        drawPieces(&painter);
    drawLoopMarkers(&painter);
}

QSGNode *TimelineItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) {
    auto *node = static_cast<TimelineNode *>(oldNode);
    if (m_ruler.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new TimelineNode(window());
    const auto target = boundingRect().translated(m_textureOffset);
    if (!node->syncRuler(window(), m_ruler, target) ||
        !node->syncMarker(window(), m_ruler, target, tickToX(m_position), m_devicePhase,
                          m_playheadColor)) {
        delete node;
        return nullptr;
    }
    return node;
}

void TimelineItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    if (next != previous)
        requestRuler();
}

void TimelineItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        requestRuler();
    if ((change == ItemVisibleHasChanged && !data.boolValue) ||
        (change == ItemSceneChange && !data.window))
        cancelLoopDrag();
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

void TimelineItem::drawBar(QPainter *painter, int tick, int bar) {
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
    auto y1 = height() - 24;
    auto y2 = height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineItem::drawBeat(QPainter *painter, int tick, int bar, int beat) {
    QPen pen;
    auto x = tickToX(tick);
    pen.setColor(m_beatScaleColor);
    painter->setPen(pen);
    if (beat > 0) {
        const auto text = QString::number(beat);
        auto font = FontManager::instance().musicUIFont(13);
        auto color = m_beatScaleColor;
        auto devicePixelRatio = painter->device()->devicePixelRatio();
        const auto pixmap = cachedTextPixmap(text, font, color, devicePixelRatio);
        const QRectF textRect(x + m_textPaddingLeft, m_loopRegionHeight, pixmap.width(),
                              pixmap.height());
        painter->drawPixmap(textRect.topLeft(), pixmap);
    }

    pen.setColor(m_beatTickColor);
    painter->setPen(pen);
    auto y1 = height() - 16;
    auto y2 = height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineItem::drawSubdivision(QPainter *painter, int tick, int level, int levelCount) {
    const double ratio = levelCount > 1 ? static_cast<double>(level) / (levelCount - 1) : 0.0;
    QPen pen;
    auto x = tickToX(tick);
    pen.setColor(blendColor(m_subdivisionFromColor, m_subdivisionToColor, ratio));
    painter->setPen(pen);
    constexpr int strongestLineHeight = 12;
    constexpr int weakestLineHeight = 6;
    const int lineHeight =
        strongestLineHeight - qRound((strongestLineHeight - weakestLineHeight) * ratio);
    auto y1 = height() - lineHeight;
    auto y2 = height();
    painter->drawLine(QLineF(x, y1, x, y2));
}

void TimelineItem::wheelEvent(QWheelEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    emit wheelHorScale(event);
    event->accept();
}

void TimelineItem::mousePressEvent(QMouseEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    if (event->button() == Qt::LeftButton) {
        const auto loopSettings = appStatus->loopSettings.get();
        if (loopSettings.enabled && m_canEditLoop) {
            m_loopDragMode = hitTestLoop(event->position().toPoint());
            if (m_loopDragMode != None) {
                if (!playbackController->beginLoopSettingsEdit()) {
                    m_loopDragMode = None;
                    event->ignore();
                    return;
                }
                m_originalLoop = loopSettings;
                m_loopDragStartPos = static_cast<int>(xToTick(event->position().toPoint().x()));
                // Change cursor to closed hand when dragging
                if (m_loopDragMode == DragBody) {
                    setCursor(Qt::ClosedHandCursor);
                }
                event->accept();
                return;
            }
        }
        emit setLastPositionTriggered(xToTick(event->position().x()));
        event->accept();
    } else {
        event->ignore();
    }
}

void TimelineItem::mouseMoveEvent(QMouseEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_loopDragMode != None && m_canEditLoop) {
        auto loopSettings = appStatus->loopSettings.get();
        const bool noSnap = event->modifiers() & Qt::AltModifier;
        const int mouseTick = static_cast<int>(xToTick(event->position().toPoint().x()));
        const int quantizeInterval =
            noSnap ? 1
                   : logicalGridStepForScale(width() > 0 ? (m_endTick - m_startTick) / width() : 0,
                                             mouseTick);
        const int currentTick =
            TimelineSnapUtils::snapNearest(mouseTick, quantizeInterval, timeline());
        const int deltaTick = currentTick - m_loopDragStartPos;

        if (m_loopDragMode == DragStart) {
            int newStart = qMax(0, TimelineSnapUtils::snapNearest(m_originalLoop.start + deltaTick,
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
            int newStart = qMax(0, TimelineSnapUtils::snapNearest(m_originalLoop.start + deltaTick,
                                                                  quantizeInterval, timeline()));
            loopSettings.start = newStart;
        }
        playbackController->previewLoopSettings(loopSettings);
        event->accept();
        return;
    }

    updateCursor(event->position().toPoint());

    if (event->buttons() & Qt::LeftButton) {
        emit setLastPositionTriggered(xToTick(event->position().x()));
    }
    event->accept();
}

void TimelineItem::mouseReleaseEvent(QMouseEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_loopDragMode != None) {
        const auto loopSettings = appStatus->loopSettings.get();
        m_loopDragMode = None;
        playbackController->commitLoopSettingsEdit(loopSettings);
        updateCursor(event->position().toPoint());
        event->accept();
        return;
    }
    event->accept();
}

void TimelineItem::cancelLoopDrag() {
    if (m_loopDragMode == None)
        return;
    m_loopDragMode = None;
    const SingletonRegistry::Scope scope(m_context);
    if (playbackController)
        playbackController->commitLoopSettingsEdit(m_originalLoop);
    setCursor(Qt::ArrowCursor);
}

void TimelineItem::mouseUngrabEvent() {
    cancelLoopDrag();
}

void TimelineItem::hoverMoveEvent(QHoverEvent *event) {
    const SingletonRegistry::Scope scope(m_context);
    updateCursor(event->position().toPoint());
}

void TimelineItem::hoverLeaveEvent(QHoverEvent *) {
    setCursor(Qt::ArrowCursor);
}

void TimelineItem::onPiecesChanged(const QList<InferPiece *> &pieces) {
    for (const auto &connection : std::as_const(m_pieceConnections))
        disconnect(connection);
    m_pieceConnections.clear();
    m_previousStatus.clear();
    m_transitions.clear();
    for (const auto piece : pieces) {
        m_previousStatus[piece->id()] = piece->acousticInferStatus;
        m_pieceConnections.append(connect(
            piece, &InferPiece::statusChanged, this, [this, piece](InferStatus /*newStatus*/) {
                const InferStatus oldStatus = m_previousStatus.value(piece->id(), Pending);
                m_previousStatus[piece->id()] = piece->acousticInferStatus;
                if (!m_pulseTimer.isActive()) {
                    m_pulseElapsed.start();
                    m_pulseTimer.start();
                }
                startTransition(piece, oldStatus);
                if (!m_pieceUpdateThrottle.isActive())
                    m_pieceUpdateThrottle.start();
            }));
        m_pieceConnections.append(connect(piece, &InferPiece::stateChanged, this, [this] {
            if (!m_pieceUpdateThrottle.isActive())
                m_pieceUpdateThrottle.start();
        }));
    }
    updatePulseTimer();
    requestRuler();
}

void TimelineItem::drawPieces(QPainter *painter) const {
    for (const auto &piece : m_clip->pieces()) {
        drawPiece(painter, piece);
    }

    // Phrases skipped by segmentation never get a piece and would leave the
    // silent range unmarked; draw their extent in the failed color instead
    const auto &skipped = m_clip->skippedPhraseRanges();
    if (skipped.isEmpty())
        return;
    auto penWidth = 2;
    auto y = height() - penWidth / 2;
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

void TimelineItem::drawPiece(QPainter *painter, const InferPiece *piece) const {
    auto penWidth = 2;
    auto y = height() - penWidth / 2;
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
        if (elapsed < it->duration) {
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

void TimelineItem::drawPieceDebugOverlay(QPainter *painter, const InferPiece *piece) const {
    auto y = height() - 1;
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
    painter->drawRect(QRectF(headX, 0, pieceStartX - headX, height()));

    painter->setPen(QColor(92, 206, 219));
    painter->drawLine(headX, 0, headX, height());

    // Draw padding start range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(222, 164, 224, 64));
    painter->drawRect(QRectF(pieceStartX, 0, firstNoteStartX - pieceStartX, height()));

    painter->setPen(QColor(222, 164, 224));
    painter->drawLine(pieceStartX, 0, pieceStartX, height());

    // Draw notes range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(155, 186, 255, 64));
    painter->drawRect(QRectF(firstNoteStartX, 0, lastNoteEndX - firstNoteStartX, height()));

    painter->setPen(QColor(155, 186, 255));
    painter->drawLine(firstNoteStartX, 0, firstNoteStartX, height());
    painter->drawLine(lastNoteEndX, 0, lastNoteEndX, height());

    // Draw padding end range
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(184, 196, 116, 64));
    painter->drawRect(QRectF(lastNoteEndX, 0, pieceEndX - lastNoteEndX, height()));

    painter->setPen(QColor(184, 196, 116));
    painter->drawLine(pieceEndX, 0, pieceEndX, height());
}

double TimelineItem::tickToX(double tick) const {
    if (m_endTick <= m_startTick)
        return 0;
    return width() * ((tick - m_startTick) / (m_endTick - m_startTick));
}

double TimelineItem::xToTick(double x) const {
    if (width() <= 0)
        return m_startTick;
    auto tick = 1.0 * x / width() * (m_endTick - m_startTick) + m_startTick;
    if (tick < 0)
        tick = 0;
    return tick;
}

void TimelineItem::drawLoopBackground(QPainter *painter) const {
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
    painter->drawRect(QRectF(startX, 0, endX - startX, height()));
}

void TimelineItem::drawLoopMarkers(QPainter *painter) const {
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

TimelineItem::LoopDragMode TimelineItem::hitTestLoop(const QPoint &pos) const {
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

void TimelineItem::updateCursor(const QPoint &pos) {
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

QColor TimelineItem::playheadColor() const {
    return m_playheadColor;
}

void TimelineItem::setPlayheadColor(const QColor &color) {
    if (m_playheadColor == color)
        return;
    m_playheadColor = color;
    QQuickItem::update();
}

QColor TimelineItem::barScaleColor() const {
    return m_barScaleColor;
}

void TimelineItem::setBarScaleColor(const QColor &color) {
    if (m_barScaleColor == color)
        return;
    m_barScaleColor = color;
    requestRuler();
}

QColor TimelineItem::barTickColor() const {
    return m_barTickColor;
}

void TimelineItem::setBarTickColor(const QColor &color) {
    if (m_barTickColor == color)
        return;
    m_barTickColor = color;
    requestRuler();
}

QColor TimelineItem::beatScaleColor() const {
    return m_beatScaleColor;
}

void TimelineItem::setBeatScaleColor(const QColor &color) {
    if (m_beatScaleColor == color)
        return;
    m_beatScaleColor = color;
    requestRuler();
}

QColor TimelineItem::beatTickColor() const {
    return m_beatTickColor;
}

void TimelineItem::setBeatTickColor(const QColor &color) {
    if (m_beatTickColor == color)
        return;
    m_beatTickColor = color;
    requestRuler();
}

QColor TimelineItem::subdivisionFromColor() const {
    return m_subdivisionFromColor;
}

void TimelineItem::setSubdivisionFromColor(const QColor &color) {
    if (m_subdivisionFromColor == color)
        return;
    m_subdivisionFromColor = color;
    requestRuler();
}

QColor TimelineItem::subdivisionToColor() const {
    return m_subdivisionToColor;
}

void TimelineItem::setSubdivisionToColor(const QColor &color) {
    if (m_subdivisionToColor == color)
        return;
    m_subdivisionToColor = color;
    requestRuler();
}

QColor TimelineItem::loopMarkerColor() const {
    return m_loopMarkerColor;
}

void TimelineItem::setLoopMarkerColor(const QColor &color) {
    if (m_loopMarkerColor == color)
        return;
    m_loopMarkerColor = color;
    requestRuler();
}

QColor TimelineItem::loopMarkerDisabledColor() const {
    return m_loopMarkerDisabledColor;
}

void TimelineItem::setLoopMarkerDisabledColor(const QColor &color) {
    if (m_loopMarkerDisabledColor == color)
        return;
    m_loopMarkerDisabledColor = color;
    requestRuler();
}

QColor TimelineItem::piecePendingColor() const {
    return m_piecesColors[0];
}

void TimelineItem::setPiecePendingColor(const QColor &color) {
    if (m_piecesColors[0] == color)
        return;
    m_piecesColors[0] = color;
    requestRuler();
}

QColor TimelineItem::pieceRunningColor() const {
    return m_piecesColors[1];
}

void TimelineItem::setPieceRunningColor(const QColor &color) {
    if (m_piecesColors[1] == color)
        return;
    m_piecesColors[1] = color;
    requestRuler();
}

QColor TimelineItem::pieceSuccessColor() const {
    return m_piecesColors[2];
}

void TimelineItem::setPieceSuccessColor(const QColor &color) {
    if (m_piecesColors[2] == color)
        return;
    m_piecesColors[2] = color;
    requestRuler();
}

QColor TimelineItem::pieceFailedColor() const {
    return m_piecesColors[3];
}

void TimelineItem::setPieceFailedColor(const QColor &color) {
    if (m_piecesColors[3] == color)
        return;
    m_piecesColors[3] = color;
    requestRuler();
}

void TimelineItem::updatePulseTimer() {
    const bool hasRunning =
        m_clip &&
        std::any_of(m_clip->pieces().cbegin(), m_clip->pieces().cend(),
                    [](const InferPiece *piece) { return piece->acousticInferStatus == Running; });
    const bool needsAnimation = hasRunning || !m_transitions.isEmpty();
    if (needsAnimation && !m_pulseTimer.isActive()) {
        m_pulseElapsed.start();
        m_pulseTimer.start();
    } else if (!needsAnimation && m_pulseTimer.isActive()) {
        m_pulseTimer.stop();
    }
}

void TimelineItem::startTransition(InferPiece *piece, InferStatus oldStatus) {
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
    m_transitions[piece->id()] = {fromColor, m_pulseElapsed.elapsed()};
}

QColor TimelineItem::pieceRunningColorHigh() const {
    return m_runningColorHigh;
}

void TimelineItem::setPieceRunningColorHigh(const QColor &color) {
    if (m_runningColorHigh == color)
        return;
    m_runningColorHigh = color;
    requestRuler();
}
