#include "InfoLaneItem.h"

#include "Controller/PlaybackController.h"
#include "UI/Utils/ScreenTextImage.h"
#include "UI/Views/Common/EditorRhiGeometry.h"
#include "Utils/FontManager.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/MusicBase/MusicTime.h>
#include <lite/MusicBase/MusicTimeConverter.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/ObjectContext.h>

#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {
    constexpr int markerWidth = 2;
    constexpr int textLeftPadding = 6; // from the marker's left edge
    constexpr int textRightPadding = 6;
    constexpr int chipMinGap = 2; // keep neighbor chips visually apart

    QColor blendColor(const QColor &from, const QColor &to, double ratio) {
        if (ratio < 0)
            ratio = 0;
        else if (ratio > 1)
            ratio = 1;
        return QColor(static_cast<int>(from.red() + (to.red() - from.red()) * ratio),
                      static_cast<int>(from.green() + (to.green() - from.green()) * ratio),
                      static_cast<int>(from.blue() + (to.blue() - from.blue()) * ratio));
    }
}

namespace {
    // Seconds-scale divisions in milliseconds. Every entry divides the next one,
    // so zooming out removes lines instead of reflowing them.
    constexpr std::array<double, 16> kStepCandidates = {
        100,   200,   500,    1000,   2000,   5000,   10000,   15000,
        30000, 60000, 120000, 300000, 600000, 900000, 1800000, 3600000};

    // Room a label needs before the next division; matches the marker chips'
    // minimum spacing closely enough that all lanes read the same at a glance.
    constexpr double kMinimumLabelSpacingPx = 64;
    constexpr int kTextLeftPadding = 4;
    constexpr int kMaximumDivisions = 2000;

    // The step lands a division exactly on the minimum spacing and the positions
    // go through ticks, so the spacing comparison needs some slack.
    constexpr double kSpacingTolerancePx = 0.5;
    // Tempo points are ticks, so a segment boundary rarely falls on a division of
    // the millisecond grid. Accept a boundary a hair above a grid line instead of
    // starting the segment one whole step later.
    constexpr double kGridToleranceMs = 1e-6;

    double chooseStep(const double pixelsPerMillisecond) {
        if (pixelsPerMillisecond <= 0)
            return kStepCandidates.front();
        for (const auto step : kStepCandidates) {
            if (step * pixelsPerMillisecond >= kMinimumLabelSpacingPx)
                return step;
        }
        return kStepCandidates.back();
    }

    bool isMinuteBoundary(const double milliseconds) {
        return qRound64(milliseconds) % 60000 == 0;
    }

    bool isWholeSecond(const double milliseconds) {
        return qRound64(milliseconds) % 1000 == 0;
    }
} // namespace

namespace {
    struct LaneNode final : QSGNode {
        explicit LaneNode(QQuickWindow *window) : image(window->createImageNode()) {
            image->setOwnsTexture(true);
            image->setFiltering(QSGTexture::Nearest);
            appendChildNode(image);
            appendChildNode(lines);
        }

        QSGImageNode *image;
        QSGNode *lines = new QSGNode;
        qint64 snapshotKey = 0;
    };
}

InfoLaneItem::InfoLaneItem(Kind kind, QQuickItem *parent, ThemeSource theme)
    : QQuickItem(parent), m_kind(kind), m_document(SingletonRegistry::current()),
      m_font(QGuiApplication::font()), m_backdrop(QGuiApplication::palette().window().color()) {
    ObjectContext::bind(this);
    setFlag(ItemHasContents);
    setClip(true);
    const bool editable = kind == Kind::Tempo || kind == Kind::TimeSignature;
    if (editable) {
        setAcceptedMouseButtons(Qt::LeftButton);
        setAcceptHoverEvents(true);
    }
    applyTheme();
    if (theme == ThemeSource::ApplicationPalette) {
        ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                               &InfoLaneItem::applyTheme);
    }
    if (kind != Kind::Header) {
        const auto bindTimeline = [this] { setTimeline(appModel->timeline()); };
        bindTimeline();
        ObjectContext::connect(appModel, &AppModel::modelChanged, this, bindTimeline);
        ObjectContext::connect(appModel, &AppModel::timelineChanged, this, bindTimeline);
        m_position = playbackController->position();
        m_lastPosition = playbackController->lastPosition();
        connect(playbackController, &PlaybackController::visualPositionChanged, this,
                [this](double tick) {
                    if (m_position != tick) {
                        m_position = tick;
                        update();
                    }
                });
        connect(playbackController, &PlaybackController::lastPositionChanged, this,
                [this](double tick) {
                    if (m_lastPosition != tick) {
                        m_lastPosition = tick;
                        refresh();
                    }
                });
    }
    refresh();
}

void InfoLaneItem::applyTheme() {
    auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &target, const char *token) {
        const auto value = theme->semanticColor(QString::fromLatin1(token));
        if (value.isValid())
            target = value;
    };
    const bool seconds = m_kind == Kind::Seconds;
    load(m_backdrop,
         (seconds || m_kind == Kind::Header) ? "surface.panel" : "editor.canvasAlternate");
    load(m_separatorColor, "border.subtle");
    load(m_textColor, seconds ? "editor.playhead" : "text.secondary");
    load(m_minorTextColor, "timeline.ruler.beatScale");
    load(m_markerColor, "text.secondary");
    load(m_hoverFillColor, "control.fill.hover");
    load(m_barLineColor, seconds ? "timeline.ruler.barTick" : "editor.grid.bar");
    load(m_beatLineColor, seconds ? "timeline.ruler.beatTick" : "editor.grid.beat");
    load(m_commonLineColor, seconds ? "timeline.ruler.subdivisionTo" : "editor.grid.subdivision");
    load(m_playheadColor, "editor.playhead");
    load(m_lastPlayheadColor, "editor.lastPlayhead");
    refresh();
}

void InfoLaneItem::refresh() {
    polish();
    update();
}

void InfoLaneItem::setBackgroundProvider(std::function<QImage()> provider) {
    m_background = std::move(provider);
    refresh();
}

void InfoLaneItem::setRasterOrigin(const QPointF &origin) {
    if (m_origin == origin)
        return;
    const auto dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const auto oldPixels = m_origin * dpr;
    m_origin = origin;
    const auto pixels = origin * dpr;
    if (pixels - QPointF(pixels.toPoint()) != oldPixels - QPointF(oldPixels.toPoint()))
        refresh();
}

void InfoLaneItem::setLaneFont(const QFont &font) {
    if (font == m_font)
        return;
    m_font = font;
    rebuildChips();
    updateTitleSize();
    refresh();
}

void InfoLaneItem::setTitle(const QString &title) {
    if (m_title != title) {
        m_title = title;
        updateTitleSize();
        refresh();
    }
}

void InfoLaneItem::setTitleMargins(int left, int right) {
    m_titleLeft = left;
    m_titleRight = right;
    updateTitleSize();
    refresh();
}

void InfoLaneItem::updateTitleSize() {
    if (m_kind == Kind::Header) {
        const QFontMetrics metrics(m_font);
        setImplicitSize(m_titleLeft + metrics.horizontalAdvance(m_title) + m_titleRight,
                        metrics.height());
    }
}

void InfoLaneItem::setTimeline(const Timeline &value) {
    ITimelinePainter::setTimeline(value);
    rebuildChips();
    refresh();
}

void InfoLaneItem::rebuildChips() {
    m_chips.clear();
    m_hoveredChip = -1;
    const QFontMetrics metrics(m_font);
    if (m_kind == Kind::Tempo) {
        for (const auto &tempo : timeline().tempos()) {
            auto text = Tempo::formatValue(tempo.value);
            m_chips.append({tempo.pos, tempo.pos, text, metrics.horizontalAdvance(text)});
        }
    } else if (m_kind == Kind::TimeSignature) {
        for (const auto &sig : timeline().timeSignatures()) {
            auto text = QStringLiteral("%L1/%L2").arg(sig.numerator).arg(sig.denominator);
            m_chips.append({sig.barIndex, timeline().barToTick(sig.barIndex), text,
                            metrics.horizontalAdvance(text)});
        }
    }
}

void InfoLaneItem::setQuantize(int quantize) {
    ITimelinePainter::setQuantize(quantize);
    refresh();
}

void InfoLaneItem::setTimeRange(double start, double end) {
    if (!std::isfinite(start) || !std::isfinite(end) || (start == m_startTick && end == m_endTick))
        return;
    m_startTick = start;
    m_endTick = end;
    refresh();
}

double InfoLaneItem::tickToX(double tick) const {
    return m_endTick > m_startTick ? width() * (tick - m_startTick) / (m_endTick - m_startTick) : 0;
}

double InfoLaneItem::xToTick(double x) const {
    return width() > 0 ? std::max(0.0, x / width() * (m_endTick - m_startTick) + m_startTick)
                       : m_startTick;
}

QRectF InfoLaneItem::chipRect(int index) const {
    const auto &chip = m_chips.at(index);
    const auto x = tickToX(chip.tick);
    auto right = x + textLeftPadding + chip.textWidth + textRightPadding;
    if (index + 1 < m_chips.size())
        right = qMin(right, tickToX(m_chips.at(index + 1).tick) - chipMinGap);
    return {x, 0.0, qMax(right - x, double(markerWidth)), height()};
}

int InfoLaneItem::chipIndexAt(const QPointF &pos) const {
    if (!contains(pos))
        return -1;
    auto first = std::lower_bound(m_chips.cbegin(), m_chips.cend(), xToTick(pos.x() - markerWidth),
                                  [](const Chip &chip, double tick) { return chip.tick < tick; });
    if (first != m_chips.cbegin())
        --first;
    for (auto it = first; it != m_chips.cend() && tickToX(it->tick) <= pos.x(); ++it) {
        const auto index = int(it - m_chips.cbegin());
        if (chipRect(index).contains(pos))
            return index;
    }
    return -1;
}

int InfoLaneItem::editLocation(const QPointF &point) const {
    const int index = chipIndexAt(point);
    if (index >= 0)
        return m_chips[index].id;
    const int tick = std::max(0, qRound(xToTick(point.x())));
    if (m_kind == Kind::TimeSignature)
        return timeline().tickToTime(tick).measure;
    const double ticksPerPixel = width() > 0 ? (xToTick(width()) - xToTick(0)) / width() : 0;
    return std::max(
        0, TimelineSnapUtils::snapNearest(tick, logicalGridStepForScale(ticksPerPixel, tick)));
}

void InfoLaneItem::mousePressEvent(QMouseEvent *event) {
    event->setAccepted(event->button() == Qt::LeftButton);
}

void InfoLaneItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    const SingletonRegistry::Scope scope(m_document);
    emit editRequested(editLocation(event->position().toPoint()));
    event->accept();
}

void InfoLaneItem::requestContextMenu(const QPointF &local, const QPoint &global) {
    const auto index = chipIndexAt(local);
    if (index >= 0) {
        const SingletonRegistry::Scope scope(m_document);
        emit markerMenuRequested(m_chips.at(index).id, global);
    }
}

bool InfoLaneItem::event(QEvent *event) {
    if (event->type() == QEvent::ContextMenu &&
        (m_kind == Kind::Tempo || m_kind == Kind::TimeSignature)) {
        const auto *menu = static_cast<QContextMenuEvent *>(event);
        requestContextMenu(mapFromScene(menu->pos()), menu->globalPos());
        event->accept();
        return true;
    }
    return QQuickItem::event(event);
}

void InfoLaneItem::hoverAt(const QPointF &position) {
    const auto index = chipIndexAt(position.toPoint());
    if (m_hoveredChip != index) {
        m_hoveredChip = index;
        refresh();
    }
}

void InfoLaneItem::clearHover() {
    if (m_hoveredChip != -1) {
        m_hoveredChip = -1;
        refresh();
    }
}

void InfoLaneItem::hoverEnterEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void InfoLaneItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void InfoLaneItem::hoverLeaveEvent(QHoverEvent *) {
    clearHover();
}

void InfoLaneItem::wheelEvent(QWheelEvent *event) {
    if (m_kind == Kind::Header) {
        event->ignore();
        return;
    }
    const SingletonRegistry::Scope scope(m_document);
    event->accept();
    if (event->modifiers() == Qt::ControlModifier)
        emit wheelHorScale(event);
    else if (event->modifiers() == Qt::AltModifier)
        emit wheelVerScale(event);
    else if (event->modifiers() == Qt::ShiftModifier)
        emit wheelHorScroll(event);
    else if (event->modifiers() == Qt::NoModifier)
        emit wheelVerScroll(event);
    else
        event->ignore();
}

void InfoLaneItem::drawBar(QPainter *painter, const int tick, const int bar) {
    Q_UNUSED(bar);
    const auto x = tickToX(tick);
    painter->setPen(m_barLineColor);
    painter->drawLine(QLineF(x, 0, x, height()));
}

void InfoLaneItem::drawBeat(QPainter *painter, const int tick, const int bar, const int beat) {
    Q_UNUSED(bar);
    Q_UNUSED(beat);
    const auto x = tickToX(tick);
    painter->setPen(m_beatLineColor);
    painter->drawLine(QLineF(x, 0, x, height()));
}

void InfoLaneItem::drawSubdivision(QPainter *painter, const int tick, const int level,
                                   const int levelCount) {
    const auto x = tickToX(tick);
    const double ratio = levelCount > 1 ? static_cast<double>(level) / (levelCount - 1) : 0.0;
    painter->setPen(blendColor(m_beatLineColor, m_commonLineColor, ratio));
    painter->drawLine(QLineF(x, 0, x, height()));
}

void InfoLaneItem::paintChips(QPainter &painter) {
    drawTimeline(&painter, m_startTick, m_endTick, width());
    auto first = std::lower_bound(m_chips.cbegin(), m_chips.cend(), m_startTick,
                                  [](const Chip &chip, double tick) { return chip.tick < tick; });
    if (first != m_chips.cbegin())
        --first;
    const QFontMetrics metrics(m_font);
    for (auto it = first; it != m_chips.cend() && it->tick <= m_endTick; ++it) {
        const auto index = int(it - m_chips.cbegin());
        const auto chipArea = chipRect(index);
        if (chipArea.right() < 0)
            continue;
        if (index == m_hoveredChip)
            painter.fillRect(chipArea, m_hoverFillColor);
        painter.fillRect(QRectF(chipArea.left(), 0, markerWidth, height()), m_markerColor);
        const QRectF textArea(chipArea.left() + textLeftPadding, 0,
                              chipArea.width() - textLeftPadding, height());
        if (textArea.width() >= 4) {
            painter.setPen(m_textColor);
            painter.drawText(
                textArea, Qt::AlignLeft | Qt::AlignVCenter,
                metrics.elidedText(it->text, Qt::ElideRight, qFloor(textArea.width())));
        }
    }
}

QList<InfoLaneItem::Division> InfoLaneItem::divisionsInView(qreal laneWidth) const {
    QList<Division> divisions;
    const auto startTick = m_startTick;
    const auto endTick = m_endTick;
    if (laneWidth <= 0 || endTick <= startTick)
        return divisions;

    const auto &projectTimeline = timeline();
    const auto pixelsPerTick = laneWidth / (endTick - startTick);
    // Pixel position of the last label; a tempo change can put the first division
    // of a segment inside the gap the previous one already left.
    auto lastLabelX = std::numeric_limits<double>::lowest();

    const auto &tempos = projectTimeline.tempos();
    auto first = std::upper_bound(tempos.cbegin(), tempos.cend(), startTick,
                                  [](double tick, const Tempo &tempo) { return tick < tempo.pos; });
    if (first != tempos.cbegin())
        --first;
    for (auto it = first; it != tempos.cend() && it->pos < endTick; ++it) {
        const auto &tempo = *it;
        const auto segmentStartTick = std::max<double>(tempo.pos, startTick);
        const auto next = std::next(it);
        const auto segmentEndTick =
            next != tempos.cend() ? std::min<double>(next->pos, endTick) : endTick;
        if (segmentEndTick <= segmentStartTick)
            continue;

        // Milliseconds map linearly onto pixels inside one constant-tempo
        // segment, so each segment picks the step its own density allows. A fast
        // stretch then keeps its labels near the minimum spacing instead of
        // inheriting the coarse step a slow stretch in the same window needs.
        const auto segmentStartMs = projectTimeline.tickToMs(segmentStartTick);
        const auto segmentEndMs = projectTimeline.tickToMs(segmentEndTick);
        const auto pixelsPerMs =
            pixelsPerTick * tempo.value * MusicTime::ticksPerQuarterNote / 60000.0;
        const auto step = chooseStep(pixelsPerMs);
        const auto withTenths = step < 1000;
        const auto atWindowEnd = segmentEndTick >= endTick;

        // The window's left edge cuts through an interval, so the first run keeps
        // the grid line it already passed and lets the painter clip that label at
        // the edge. Every later run starts on the first line it owns.
        auto divisionMs = segmentStartTick <= startTick
                              ? std::floor(segmentStartMs / step) * step
                              : std::ceil((segmentStartMs - kGridToleranceMs) / step) * step;
        if (divisionMs <= 0)
            divisionMs = 0;
        for (; divisionMs < segmentEndMs - kGridToleranceMs ||
               (atWindowEnd && divisionMs <= segmentEndMs + kGridToleranceMs);
             divisionMs += step) {
            if (divisions.size() >= kMaximumDivisions)
                return divisions;
            const auto x = laneWidth * (projectTimeline.msToTick(divisionMs) - startTick) /
                           (endTick - startTick);
            // Where the new segment starts mid-gap the division keeps its tick
            // line and drops the label: two labels that close would overlap.
            const auto labeled = x - lastLabelX + kSpacingTolerancePx >= kMinimumLabelSpacingPx;
            if (labeled)
                lastLabelX = x;
            divisions.append({divisionMs, x, withTenths, labeled});
        }
    }
    return divisions;
}

void InfoLaneItem::paintSeconds(QPainter &painter) const {
    const auto divisions = divisionsInView(width());
    if (divisions.isEmpty())
        return;

    // Same ruler geometry as the bar/beat ruler: labels near the top, ticks
    // rising from the bottom edge, shorter as the division gets finer.
    painter.setFont(FontManager::instance().musicUIFont(13));
    const auto majorTickTop = qMax(0.0, height() - 20);
    const auto minorTickTop = qMax(0.0, height() - 14);
    const auto faintTickTop = qMax(0.0, height() - 7);

    for (const auto &division : divisions) {
        if (division.x > width())
            break;

        // Whole minutes read as the "bar" of this axis, whole seconds as
        // "beats", anything finer as subdivisions.
        const auto minute = isMinuteBoundary(division.milliseconds);
        const auto wholeSecond = isWholeSecond(division.milliseconds);
        if (division.x >= 0) {
            painter.setPen(minute        ? barLineColor()
                           : wholeSecond ? beatLineColor()
                                         : commonLineColor());
            painter.drawLine(QLineF(division.x,
                                    minute        ? majorTickTop
                                    : wholeSecond ? minorTickTop
                                                  : faintTickTop,
                                    division.x, height()));
        }
        if (!division.labeled)
            continue;

        // The step keeps neighboring labels apart, so a label is never elided.
        // Near the viewport edge the painter clips whatever hangs over.
        const auto labelStart = division.x + kTextLeftPadding;
        if (labelStart >= width())
            continue;
        painter.setPen(minute ? textColor() : minorTextColor());
        painter.drawText(
            QRectF(labelStart, 0, width() - labelStart, height()), Qt::AlignLeft | Qt::AlignVCenter,
            MusicTimeConverter::formatSecondsLabel(division.milliseconds, division.withTenths));
    }
}

void InfoLaneItem::paintSurface(QPainter &painter) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(m_phase / painter.device()->devicePixelRatioF());
    painter.setFont(m_font);
    if (!m_background && m_separatorColor.isValid())
        painter.fillRect(QRectF(0, 0, width(), 1), m_separatorColor);
    if (m_kind == Kind::Header) {
        const auto textArea = boundingRect().adjusted(m_titleLeft, 0, -m_titleRight, 0);
        painter.setClipRect(textArea, Qt::IntersectClip);
        painter.setPen(m_textColor);
        painter.drawText(textArea, Qt::AlignLeft | Qt::AlignVCenter, m_title);
        return;
    }
    if (m_kind == Kind::Seconds)
        paintSeconds(painter);
    else
        paintChips(painter);
    const auto x = tickToX(m_lastPosition);
    if (x >= 0 && x <= width()) {
        painter.setPen(QPen(m_lastPlayheadColor, 1, Qt::DashLine));
        painter.drawLine(QLineF(x, 0, x, height()));
    }
}

void InfoLaneItem::updatePolish() {
    if (!window())
        return;
    const auto dpr = window()->effectiveDevicePixelRatio();
    const auto pixels = (size() * dpr).toSize();
    if (pixels.isEmpty()) {
        m_snapshot = {};
        return;
    }
    const auto scenePx = mapToScene(QPointF()) * dpr;
    const auto origin = scenePx + m_origin * dpr;
    m_phase = origin - QPointF(origin.toPoint());
    m_textureOffset = (QPointF(scenePx.toPoint()) - scenePx) / dpr;
    const SingletonRegistry::Scope scope(m_document);
    const auto format =
        m_backdrop.alpha() == 255 ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied;
    const auto background = m_background ? m_background() : QImage{};
    if (!background.isNull() && background.size() == pixels)
        m_snapshot = background;
    else {
        if (m_snapshot.size() != pixels || m_snapshot.format() != format)
            m_snapshot = QImage(pixels, format);
        m_snapshot.setDevicePixelRatio(dpr);
        m_snapshot.fill(m_backdrop);
    }
    if (m_snapshot.format() == QImage::Format_RGB32) {
        ScreenTextImage screen(std::move(m_snapshot));
        QPainter painter(&screen);
        paintSurface(painter);
        painter.end();
        m_snapshot = screen;
    } else {
        QPainter painter(&m_snapshot);
        paintSurface(painter);
    }
}

QSGNode *InfoLaneItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<LaneNode *>(old);
    if (m_snapshot.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new LaneNode(window());
    const auto target = boundingRect().translated(m_textureOffset);
    if (m_snapshot.cacheKey() != node->snapshotKey) {
        auto *texture = window()->createTextureFromImage(m_snapshot);
        if (!texture) {
            delete node;
            return nullptr;
        }
        node->image->setTexture(texture);
        node->snapshotKey = m_snapshot.cacheKey();
    }
    node->image->setRect(target);
    QVector<EditorRhiOverlayRect> columns;
    const auto center = tickToX(m_position), dpr = m_snapshot.devicePixelRatio();
    if (m_kind != Kind::Header && center >= 0 && center <= width())
        EditorRhiGeometry::appendAntialiasedVerticalOverlay(
            columns, center * dpr + m_phase.x(), 0, m_snapshot.height(), dpr, m_playheadColor);
    auto *child = node->lines->firstChild();
    for (const auto &column : columns) {
        auto *rect = static_cast<QSGRectangleNode *>(child);
        if (rect)
            child = child->nextSibling();
        else {
            rect = window()->createRectangleNode();
            node->lines->appendChildNode(rect);
        }
        auto color = column.color;
        color.setAlphaF(color.alphaF() * column.coverage);
        const auto sx = width() / m_snapshot.width();
        rect->setColor(color);
        rect->setRect({target.x() + column.physicalViewportRect.x() * sx, target.y(),
                       column.physicalViewportRect.width() * sx, target.height()});
    }
    while (child) {
        auto *unused = child;
        child = child->nextSibling();
        delete unused;
    }
    return node;
}

void InfoLaneItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    if (next != previous)
        refresh();
}

void InfoLaneItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        refresh();
    if (change == ItemVisibleHasChanged && !data.boolValue)
        clearHover();
}

void InfoLaneItem::setBackdropColor(const QColor &color) {
    if (m_backdrop != color) {
        m_backdrop = color;
        refresh();
    }
}

void InfoLaneItem::setSeparatorColor(const QColor &color) {
    if (m_separatorColor != color) {
        m_separatorColor = color;
        refresh();
    }
}

void InfoLaneItem::setTextColor(const QColor &color) {
    if (m_textColor != color) {
        m_textColor = color;
        refresh();
    }
}

void InfoLaneItem::setMarkerColor(const QColor &color) {
    if (m_markerColor != color) {
        m_markerColor = color;
        refresh();
    }
}

void InfoLaneItem::setHoverFillColor(const QColor &color) {
    if (m_hoverFillColor != color) {
        m_hoverFillColor = color;
        refresh();
    }
}

void InfoLaneItem::setBarLineColor(const QColor &color) {
    if (m_barLineColor != color) {
        m_barLineColor = color;
        refresh();
    }
}

void InfoLaneItem::setBeatLineColor(const QColor &color) {
    if (m_beatLineColor != color) {
        m_beatLineColor = color;
        refresh();
    }
}

void InfoLaneItem::setCommonLineColor(const QColor &color) {
    if (m_commonLineColor != color) {
        m_commonLineColor = color;
        refresh();
    }
}

void InfoLaneItem::setPlayheadColor(const QColor &color) {
    if (m_playheadColor != color) {
        m_playheadColor = color;
        update();
    }
}

void InfoLaneItem::setLastPlayheadColor(const QColor &color) {
    if (m_lastPlayheadColor != color) {
        m_lastPlayheadColor = color;
        refresh();
    }
}

void InfoLaneItem::setMinorTextColor(const QColor &color) {
    if (m_minorTextColor != color) {
        m_minorTextColor = color;
        refresh();
    }
}
