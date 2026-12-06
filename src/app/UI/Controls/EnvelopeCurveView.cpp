#include "EnvelopeCurveView.h"

#include <lite/GUI/Theme/ThemeManager.h>

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QQuickWindow>
#include <qqml.h>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {
    // The curve is inset so the handles and the time labels stay inside the
    // panel and the labels have room below the baseline.
    constexpr double kPaddingLeft = 14;
    constexpr double kPaddingRight = 14;
    constexpr double kPaddingTop = 16;
    constexpr double kPaddingBottom = 30;

    constexpr double kHandleRadius = 5.5;
    constexpr double kHandleHitRadius = 15;
    constexpr double kVoiceDotRadius = 4.5;
    constexpr double kPanelRadius = 6;
    constexpr double kCurveWidth = 1.5;

    // Attack rises linearly. Decay and release flatten as they approach their
    // target, which is how hardware synth envelopes read.
    constexpr double kShapeExponent = 2.2;
    constexpr double kCurveSampleStep = 1.5;

    constexpr int kGridStepMsec = 200;
    constexpr int kVerticalGridSteps = 4;
    constexpr int kLabelPixelSize = 9;

    // A released note keeps its dot on the curve for a moment after the
    // release ends so the dot does not vanish the instant it arrives.
    constexpr int kReleaseTailMsec = 260;
    constexpr int kAnimationIntervalMsec = 16;
    constexpr double kShortestSegmentMsec = 0.5;

    double decayShape(const double sustain, const double t) {
        return sustain + (1 - sustain) * std::pow(1 - t, kShapeExponent);
    }

    double releaseShape(const double sustain, const double t) {
        return sustain * std::pow(1 - t, kShapeExponent);
    }

    // Snaps a coordinate so a one pixel line covers exactly one pixel column.
    double snapToPixel(const double value) {
        return std::round(value) + 0.5;
    }
}

static void registerEnvelopeCurve() {
    qmlRegisterType<EnvelopeCurveView>("DsEditor.Options", 1, 0, "EnvelopeCurve");
}
Q_COREAPP_STARTUP_FUNCTION(registerEnvelopeCurve)

EnvelopeCurveView::EnvelopeCurveView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setImplicitSize(420, 140);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setSmooth(false);
    auto *theme = ThemeManager::instance();
    const auto applyTheme = [this, theme] {
        m_panelColor = theme->semanticColor(QStringLiteral("surface.sunken"));
        m_curveColor = theme->semanticColor(QStringLiteral("accent.default"));
        m_gridColor = theme->semanticColor(QStringLiteral("midi.envelope.grid"));
        if (!m_gridColor.isValid())
            m_gridColor = theme->semanticColor(QStringLiteral("timeline.ruler.subdivisionTo"));
        m_gridMajorColor = theme->semanticColor(QStringLiteral("midi.envelope.majorGrid"));
        if (!m_gridMajorColor.isValid())
            m_gridMajorColor = theme->semanticColor(QStringLiteral("timeline.ruler.beatTick"));
        m_labelColor = theme->semanticColor(QStringLiteral("text.secondary"));
        m_handleFillColor = theme->semanticColor(QStringLiteral("surface.panel"));
        m_handleActiveColor = theme->semanticColor(QStringLiteral("text.emphasis"));
        update();
    };
    if (theme) {
        applyTheme();
        connect(theme, &ThemeManager::themeChanged, this, applyTheme);
    }

    m_clock.start();
    m_animationTimer.setInterval(kAnimationIntervalMsec);
    connect(&m_animationTimer, &QTimer::timeout, this, &EnvelopeCurveView::advanceVoices);
}

// --- Values ---

int EnvelopeCurveView::attack() const {
    return m_attack;
}

int EnvelopeCurveView::decay() const {
    return m_decay;
}

double EnvelopeCurveView::sustain() const {
    return m_sustain;
}

int EnvelopeCurveView::release() const {
    return m_release;
}

void EnvelopeCurveView::setDefaults(const int attackMsec, const int decayMsec,
                                    const double sustainRatio, const int releaseMsec) {
    m_defaultAttack = std::clamp(attackMsec, 0, kMaxAttackMsec);
    m_defaultDecay = std::clamp(decayMsec, 0, kMaxDecayMsec);
    m_defaultSustain = std::clamp(sustainRatio, 0.0, 1.0);
    m_defaultRelease = std::clamp(releaseMsec, 0, kMaxReleaseMsec);
}

void EnvelopeCurveView::setAttack(const int msec) {
    const auto value = std::clamp(msec, 0, kMaxAttackMsec);
    if (value == m_attack)
        return;
    m_attack = value;
    update();
    emit attackChanged(m_attack);
}

void EnvelopeCurveView::setDecay(const int msec) {
    const auto value = std::clamp(msec, 0, kMaxDecayMsec);
    if (value == m_decay)
        return;
    m_decay = value;
    update();
    emit decayChanged(m_decay);
}

void EnvelopeCurveView::setSustain(const double ratio) {
    // The page's readout shows whole percents, so snap to the same grid to keep
    // the two views from disagreeing.
    const auto value = std::clamp(qRound(ratio * 100) / 100.0, 0.0, 1.0);
    if (value == m_sustain)
        return;
    m_sustain = value;
    update();
    emit sustainChanged(m_sustain);
}

void EnvelopeCurveView::setRelease(const int msec) {
    const auto value = std::clamp(msec, 0, kMaxReleaseMsec);
    if (value == m_release)
        return;
    m_release = value;
    update();
    emit releaseChanged(m_release);
}

// --- Playhead ---

void EnvelopeCurveView::noteOn(const int key) {
    Voice voice;
    voice.attackMsec = m_attack;
    voice.decayMsec = m_decay;
    voice.sustain = m_sustain;
    voice.releaseMsec = m_release;
    voice.startedAt = elapsedMsec();
    m_voices.insert(key, voice);
    if (!m_animationTimer.isActive())
        m_animationTimer.start();
    update();
}

void EnvelopeCurveView::noteOff(const int key) {
    const auto it = m_voices.find(key);
    if (it == m_voices.end() || it->releasedAt >= 0)
        return;

    auto &voice = *it;
    const auto now = elapsedMsec();
    // Sample the level before marking the voice released, otherwise it would be
    // read from the release segment instead of the held one.
    voice.releaseLevel = voiceLevel(voice, now);
    voice.traceRelease = now - voice.startedAt >= voice.attackMsec + voice.decayMsec;
    voice.releasedAt = now;
    if (!m_animationTimer.isActive())
        m_animationTimer.start();
    update();
}

void EnvelopeCurveView::allNotesOff() {
    if (m_voices.isEmpty()) {
        m_animationTimer.stop();
        return;
    }
    m_voices.clear();
    m_animationTimer.stop();
    update();
}

void EnvelopeCurveView::setElapsedTimeSource(std::function<qint64()> source) {
    m_elapsedTimeSource = std::move(source);
}

qint64 EnvelopeCurveView::elapsedMsec() const {
    return m_elapsedTimeSource ? m_elapsedTimeSource() : m_clock.elapsed();
}

QPointF EnvelopeCurveView::voicePosition(const int key) const {
    const auto it = m_voices.constFind(key);
    if (it == m_voices.constEnd())
        return {};

    const auto geo = layout();
    if (!geo.isValid())
        return {};

    const auto now = elapsedMsec();
    return {geo.xOf(voiceX(*it, now)), geo.yOf(voiceLevel(*it, now))};
}

void EnvelopeCurveView::advanceVoices() {
    const auto now = elapsedMsec();
    for (auto it = m_voices.begin(); it != m_voices.end();) {
        if (it->releasedAt >= 0 && now - it->releasedAt > it->releaseMsec + kReleaseTailMsec)
            it = m_voices.erase(it);
        else
            ++it;
    }
    if (m_voices.isEmpty())
        m_animationTimer.stop();
    update();
}

double EnvelopeCurveView::voiceLevel(const Voice &voice, const qint64 now) const {
    const auto attack = std::max<double>(voice.attackMsec, kShortestSegmentMsec);
    const auto decay = std::max<double>(voice.decayMsec, kShortestSegmentMsec);

    // A release before the decay reached the sustain node has no matching
    // segment on the drawn curve, so the dot keeps following the decay and
    // fades out where it is.
    if (voice.releasedAt < 0 || !voice.traceRelease) {
        const auto elapsed = static_cast<double>(now - voice.startedAt);
        if (elapsed < attack)
            return elapsed / attack;
        if (elapsed < attack + decay)
            return decayShape(voice.sustain, (elapsed - attack) / decay);
        return voice.sustain;
    }

    const auto release = std::max<double>(voice.releaseMsec, kShortestSegmentMsec);
    const auto elapsed = static_cast<double>(now - voice.releasedAt);
    if (elapsed >= release)
        return 0;
    return voice.releaseLevel * std::pow(1 - elapsed / release, kShapeExponent);
}

double EnvelopeCurveView::voiceX(const Voice &voice, const qint64 now) const {
    const auto sustainedAt = voice.attackMsec + voice.decayMsec;
    if (voice.releasedAt < 0 || !voice.traceRelease)
        return std::min<qint64>(now - voice.startedAt, sustainedAt);
    return sustainedAt + std::min<qint64>(now - voice.releasedAt, voice.releaseMsec);
}

double EnvelopeCurveView::voiceOpacity(const Voice &voice, const qint64 now) const {
    if (voice.releasedAt < 0 || voice.traceRelease)
        return 1.0;
    const auto fade = std::max<double>(voice.releaseMsec, 80);
    return std::max(0.0, 1.0 - static_cast<double>(now - voice.releasedAt) / fade);
}

// --- Geometry ---

bool EnvelopeCurveView::Layout::isValid() const {
    return plot.isValid() && plot.width() > 1 && plot.height() > 1 && pixelsPerMsec > 0;
}

double EnvelopeCurveView::Layout::xOf(const double msec) const {
    return plot.left() + msec * pixelsPerMsec;
}

double EnvelopeCurveView::Layout::msecOf(const double x) const {
    return (x - plot.left()) / pixelsPerMsec;
}

double EnvelopeCurveView::Layout::yOf(const double level) const {
    return plot.bottom() - level * plot.height();
}

EnvelopeCurveView::Layout EnvelopeCurveView::layout() const {
    Layout result;
    const auto area =
        boundingRect().adjusted(kPaddingLeft, kPaddingTop, -kPaddingRight, -kPaddingBottom);
    if (area.width() <= 1 || area.height() <= 1)
        return result;
    result.plot = area;
    result.pixelsPerMsec = area.width() / kWindowMsec;
    return result;
}

QPointF EnvelopeCurveView::handlePosition(const Handle handle) const {
    const auto geo = layout();
    if (!geo.isValid())
        return {};

    switch (handle) {
        case Handle::Attack:
            return {geo.xOf(m_attack), geo.yOf(1)};
        case Handle::DecaySustain:
            return {geo.xOf(m_attack + m_decay), geo.yOf(m_sustain)};
        case Handle::Release:
            return {geo.xOf(m_attack + m_decay + m_release), geo.yOf(0)};
        case Handle::None:
            break;
    }
    return {};
}

EnvelopeCurveView::Handle EnvelopeCurveView::handleAt(const QPointF &pos) const {
    Handle best = Handle::None;
    auto bestDistance = kHandleHitRadius * kHandleHitRadius;
    for (const auto handle : {Handle::Attack, Handle::DecaySustain, Handle::Release}) {
        const auto center = handlePosition(handle);
        if (center.isNull())
            continue;
        const auto dx = center.x() - pos.x();
        const auto dy = center.y() - pos.y();
        const auto distance = dx * dx + dy * dy;
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = handle;
        }
    }
    return best;
}

QPolygonF EnvelopeCurveView::curvePoints() const {
    QPolygonF points;
    const auto geo = layout();
    if (!geo.isValid())
        return points;

    const auto appendSegment = [&](const double fromMsec, const double toMsec, const auto &shape) {
        const auto span = std::abs(geo.xOf(toMsec) - geo.xOf(fromMsec));
        const auto steps = std::max(1, static_cast<int>(std::ceil(span / kCurveSampleStep)));
        for (int i = 0; i <= steps; ++i) {
            const auto t = static_cast<double>(i) / steps;
            points.append(QPointF(geo.xOf(fromMsec + (toMsec - fromMsec) * t), geo.yOf(shape(t))));
        }
    };

    // A zero length segment still emits its two ends, which draws the vertical
    // jump the envelope has there.
    appendSegment(0, m_attack, [](const double t) { return t; });
    appendSegment(m_attack, m_attack + m_decay,
                  [this](const double t) { return decayShape(m_sustain, t); });
    appendSegment(m_attack + m_decay, m_attack + m_decay + m_release,
                  [this](const double t) { return releaseShape(m_sustain, t); });
    return points;
}

// --- Painting ---

void EnvelopeCurveView::paint(QPainter *target) {
    QPainter &painter = *target;
    if (window()) {
        const auto dpr = qreal(float(window()->effectiveDevicePixelRatio()));
        const auto transform = painter.deviceTransform();
        painter.scale(dpr / transform.m11(), dpr / transform.m22());
    }
    painter.setFont(QGuiApplication::font());
    painter.setRenderHint(QPainter::Antialiasing);

    paintPanel(painter);

    const auto geo = layout();
    if (!geo.isValid())
        return;

    paintGrid(painter, geo);
    paintCurve(painter, curvePoints(), geo);
    paintLabels(painter, geo);
    paintHandles(painter);
    paintVoices(painter);
}

void EnvelopeCurveView::paintPanel(QPainter &painter) const {
    if (!m_panelColor.isValid())
        return;
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_panelColor);
    painter.drawRoundedRect(boundingRect(), kPanelRadius, kPanelRadius);
}

void EnvelopeCurveView::paintGrid(QPainter &painter, const Layout &geo) const {
    if (!m_gridColor.isValid())
        return;

    painter.setBrush(Qt::NoBrush);
    for (int msec = 0; msec <= kWindowMsec; msec += kGridStepMsec) {
        // Every second line carries a time label, so it reads as the major grid.
        const auto isMajor = msec % (2 * kGridStepMsec) == 0;
        painter.setPen(QPen(isMajor ? m_gridMajorColor : m_gridColor, 1));
        const auto x = snapToPixel(geo.xOf(msec));
        painter.drawLine(QPointF(x, geo.plot.top()), QPointF(x, geo.plot.bottom()));
    }
    painter.setPen(QPen(m_gridColor, 1));
    for (int step = 0; step <= kVerticalGridSteps; ++step) {
        const auto y = snapToPixel(geo.yOf(static_cast<double>(step) / kVerticalGridSteps));
        painter.drawLine(QPointF(geo.plot.left(), y), QPointF(geo.plot.right(), y));
    }
}

void EnvelopeCurveView::paintCurve(QPainter &painter, const QPolygonF &points,
                                   const Layout &geo) const {
    if (points.isEmpty() || !m_curveColor.isValid())
        return;

    auto fill = points;
    fill.append(QPointF(points.last().x(), geo.plot.bottom()));
    fill.append(QPointF(points.first().x(), geo.plot.bottom()));

    QLinearGradient gradient(QPointF(0, geo.plot.top()), QPointF(0, geo.plot.bottom()));
    auto topColor = m_curveColor;
    topColor.setAlphaF(0.20);
    auto bottomColor = m_curveColor;
    bottomColor.setAlphaF(0.02);
    gradient.setColorAt(0, topColor);
    gradient.setColorAt(1, bottomColor);

    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawPolygon(fill);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(m_curveColor, kCurveWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(points);
}

void EnvelopeCurveView::paintLabels(QPainter &painter, const Layout &geo) const {
    if (!m_labelColor.isValid())
        return;

    auto font = painter.font();
    font.setPixelSize(kLabelPixelSize);
    painter.setFont(font);
    painter.setPen(m_labelColor);

    const auto height = QFontMetricsF(font).height();
    const auto top = geo.plot.bottom() + 4;
    const auto drawLabel = [&](const double msec, const Qt::Alignment alignment,
                               const QString &text) {
        const auto center = geo.xOf(msec);
        const auto width = msec <= 0 ? 20.0 : 60.0;
        const auto rect = QRectF(center - width / 2, top, width, height);
        painter.drawText(rect, alignment | Qt::AlignTop, text);
    };

    drawLabel(0, Qt::AlignHCenter, QStringLiteral("0"));
    drawLabel(400, Qt::AlignHCenter, QStringLiteral("400"));
    drawLabel(800, Qt::AlignHCenter, QStringLiteral("800"));

    // The last label names the unit because the others are bare numbers.
    const auto endRect = QRectF(geo.xOf(kWindowMsec) - 60, top, 60, height);
    painter.drawText(endRect, Qt::AlignRight | Qt::AlignTop, QStringLiteral("1200 ms"));
}

void EnvelopeCurveView::paintHandles(QPainter &painter) const {
    for (const auto handle : {Handle::Attack, Handle::DecaySustain, Handle::Release}) {
        const auto center = handlePosition(handle);
        if (center.isNull())
            continue;
        const auto active = handle == m_hoveredHandle || handle == m_dragHandle;
        painter.setBrush(active ? m_curveColor : m_handleFillColor);
        painter.setPen(QPen(active ? m_handleActiveColor : m_curveColor, 2));
        painter.drawEllipse(center, kHandleRadius, kHandleRadius);
    }
}

void EnvelopeCurveView::paintVoices(QPainter &painter) const {
    if (m_voices.isEmpty())
        return;

    const auto now = elapsedMsec();
    painter.setPen(QPen(m_handleFillColor, 1.5));
    painter.setBrush(m_curveColor);
    for (auto it = m_voices.constBegin(); it != m_voices.constEnd(); ++it) {
        const auto center = voicePosition(it.key());
        if (center.isNull())
            continue;
        painter.setOpacity(voiceOpacity(*it, now));
        painter.drawEllipse(center, kVoiceDotRadius, kVoiceDotRadius);
    }
    painter.setOpacity(1.0);
}

// --- Input ---

void EnvelopeCurveView::updateHover(const QPointF &pos) {
    const auto handle = handleAt(pos);
    switch (handle) {
        case Handle::Attack:
        case Handle::Release:
            setCursor(Qt::SizeHorCursor);
            break;
        case Handle::DecaySustain:
            setCursor(Qt::SizeAllCursor);
            break;
        case Handle::None:
            unsetCursor();
            break;
    }
    if (handle == m_hoveredHandle)
        return;
    m_hoveredHandle = handle;
    update();
}

void EnvelopeCurveView::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        QQuickItem::mousePressEvent(event);
        return;
    }

    const auto handle = handleAt(event->position());
    if (handle == Handle::None) {
        QQuickItem::mousePressEvent(event);
        return;
    }

    updateHover(event->position());
    setKeepMouseGrab(true);
    m_dragHandle = handle;
    m_dragOrigin = event->position();
    m_dragStartAttack = m_attack;
    m_dragStartDecay = m_decay;
    m_dragStartSustain = m_sustain;
    m_dragStartRelease = m_release;
    update();
}

void EnvelopeCurveView::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragHandle == Handle::None) {
        updateHover(event->position());
        return;
    }

    const auto geo = layout();
    if (!geo.isValid())
        return;

    const auto deltaMsec = geo.msecOf(event->position().x()) - geo.msecOf(m_dragOrigin.x());
    switch (m_dragHandle) {
        case Handle::Attack:
            setAttack(m_dragStartAttack + qRound(deltaMsec));
            break;
        case Handle::DecaySustain:
            setDecay(m_dragStartDecay + qRound(deltaMsec));
            setSustain(m_dragStartSustain -
                       (event->position().y() - m_dragOrigin.y()) / geo.plot.height());
            break;
        case Handle::Release:
            setRelease(m_dragStartRelease + qRound(deltaMsec));
            break;
        case Handle::None:
            break;
    }
}

void EnvelopeCurveView::mouseReleaseEvent(QMouseEvent *event) {
    if (m_dragHandle == Handle::None) {
        QQuickItem::mouseReleaseEvent(event);
        return;
    }
    setKeepMouseGrab(false);
    m_dragHandle = Handle::None;
    update();
}

void EnvelopeCurveView::mouseDoubleClickEvent(QMouseEvent *event) {
    const auto handle = handleAt(event->position());
    switch (handle) {
        case Handle::Attack:
            setAttack(m_defaultAttack);
            break;
        case Handle::DecaySustain:
            setDecay(m_defaultDecay);
            setSustain(m_defaultSustain);
            break;
        case Handle::Release:
            setRelease(m_defaultRelease);
            break;
        case Handle::None:
            QQuickItem::mouseDoubleClickEvent(event);
            break;
    }
}

void EnvelopeCurveView::hoverEnterEvent(QHoverEvent *event) {
    updateHover(event->position());
}

void EnvelopeCurveView::hoverMoveEvent(QHoverEvent *event) {
    updateHover(event->position());
}

void EnvelopeCurveView::mouseUngrabEvent() {
    setKeepMouseGrab(false);
    m_dragHandle = Handle::None;
    update();
}

void EnvelopeCurveView::hoverLeaveEvent(QHoverEvent *event) {
    unsetCursor();
    if (m_hoveredHandle != Handle::None) {
        m_hoveredHandle = Handle::None;
        update();
    }
    QQuickItem::hoverLeaveEvent(event);
}

// --- Colours ---

QColor EnvelopeCurveView::panelColor() const {
    return m_panelColor;
}

void EnvelopeCurveView::setPanelColor(const QColor &color) {
    m_panelColor = color;
    update();
}

QColor EnvelopeCurveView::curveColor() const {
    return m_curveColor;
}

void EnvelopeCurveView::setCurveColor(const QColor &color) {
    m_curveColor = color;
    update();
}

QColor EnvelopeCurveView::gridColor() const {
    return m_gridColor;
}

void EnvelopeCurveView::setGridColor(const QColor &color) {
    m_gridColor = color;
    update();
}

QColor EnvelopeCurveView::gridMajorColor() const {
    return m_gridMajorColor;
}

void EnvelopeCurveView::setGridMajorColor(const QColor &color) {
    m_gridMajorColor = color;
    update();
}

QColor EnvelopeCurveView::labelColor() const {
    return m_labelColor;
}

void EnvelopeCurveView::setLabelColor(const QColor &color) {
    m_labelColor = color;
    update();
}

QColor EnvelopeCurveView::handleFillColor() const {
    return m_handleFillColor;
}

void EnvelopeCurveView::setHandleFillColor(const QColor &color) {
    m_handleFillColor = color;
    update();
}

QColor EnvelopeCurveView::handleActiveColor() const {
    return m_handleActiveColor;
}

void EnvelopeCurveView::setHandleActiveColor(const QColor &color) {
    m_handleActiveColor = color;
    update();
}
