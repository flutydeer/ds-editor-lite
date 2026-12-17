#include "MixerSliderItem.h"
#include <lite/GUI/Utils/VolumeUtils.h>

#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTouchEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr double minGain = VolumeUtils::minGain, maxGain = VolumeUtils::maxGain;
    constexpr double gainExponent = 0.4;
    constexpr qreal faderInset = 20, panInset = 5;

    bool fromTouch(const QMouseEvent *event) {
        return event->pointingDevice() &&
               event->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen;
    }
}

MixerSliderItem::MixerSliderItem(QQuickItem *parent) : QQuickItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);
    setActiveFocusOnTab(true);
    connect(this, &QQuickItem::widthChanged, this, &MixerSliderItem::trackChanged);
    connect(this, &QQuickItem::heightChanged, this, &MixerSliderItem::trackChanged);
    connect(this, &MixerSliderItem::kindChanged, this, &MixerSliderItem::trackChanged);
    connect(this, &MixerSliderItem::trackChanged, this, &MixerSliderItem::thumbChanged);
    connect(this, &MixerSliderItem::positionChanged, this, &MixerSliderItem::thumbChanged);
}

void MixerSliderItem::setKind(Kind kind) {
    if (kind == m_kind)
        return;
    cancel();
    m_kind = kind;
    setValue(m_value);
    emit kindChanged();
}

double MixerSliderItem::minimumValue() const {
    return m_kind == Gain ? minGain : -1;
}

double MixerSliderItem::maximumValue() const {
    return m_kind == Gain ? maxGain : 1;
}

double MixerSliderItem::stepSize() const {
    return m_kind == Gain ? 1.0 : 0.1;
}

double MixerSliderItem::bounded(double value) const {
    return std::clamp(value, minimumValue(), maximumValue());
}

void MixerSliderItem::setPositionValue(double value) {
    if (!qFuzzyCompare(m_position, value)) {
        m_position = value;
        emit positionChanged();
    }
}

void MixerSliderItem::setValue(double value) {
    if (!std::isfinite(value))
        return;
    value = bounded(value);
    if (m_pressed && !qFuzzyCompare(value, m_value))
        cancel();
    if (!m_pressed)
        setPositionValue(value);
    if (!qFuzzyCompare(value, m_value)) {
        m_warpPressTime.reset();
        m_value = value;
        emit valueChanged(value);
    }
}

void MixerSliderItem::commit(double value) {
    if (!std::isfinite(value))
        return;
    value = bounded(value);
    if (qFuzzyCompare(value, m_value))
        return;
    setValue(value);
    emit committed(value);
}

void MixerSliderItem::resetValue() {
    cancel();
    commit(0);
}

void MixerSliderItem::step(int direction) {
    if (direction != 0)
        commit(m_value + (direction > 0 ? 1 : -1) * stepSize());
}

QPointF MixerSliderItem::thumbCenter(double value) const {
    if (m_kind == Pan)
        return {panInset + (value + 1) * (width() - 2 * panInset) / 2, height() / 2};
    const double span = std::max(0., height() - 1 - 2 * faderInset);
    const double ratio = std::pow((value - minGain) / (maxGain - minGain), 1 / gainExponent);
    return {width() / 2, height() - 1 - faderInset - span * ratio};
}

QRectF MixerSliderItem::thumbRect() const {
    const auto center = thumbCenter(m_position);
    return m_kind == Gain ? QRectF(center.x() - 8, center.y() - 12, 16, 24)
                          : QRectF(center.x() - 1, 4, 2, std::max(0., height() - 8));
}

double MixerSliderItem::positionAt(QPointF point) const {
    if (m_kind == Pan) {
        const auto span = std::max(1., width() - 2 * panInset);
        return qRound(bounded((point.x() - panInset) * 2 / span - 1) * 10) / 10.;
    }
    const auto span = std::max(1., height() - 1 - 2 * faderInset);
    const auto ratio = std::clamp((height() - 1 - faderInset - point.y()) / span, 0., 1.);
    const auto gain = minGain + (maxGain - minGain) * std::pow(ratio, gainExponent);
    return std::abs(gain) <= 0.3 ? 0 : gain;
}

bool MixerSliderItem::beginDrag(QPointF point, bool touch) {
    if (m_kind == Gain && !thumbRect().contains(point))
        return false;
    forceActiveFocus(Qt::MouseFocusReason);
    m_pressed = true;
    const auto center = thumbCenter(m_value);
    m_offset = center - point;
    if (touch) {
        setKeepTouchGrab(true);
    } else {
        setKeepMouseGrab(true);
        const auto global = mapToGlobal(center).toPoint();
        QCursor::setPos(global);
        if (QCursor::pos() == global) {
            m_warpPoint = mapFromGlobal(global);
            m_warpPending = true;
            m_offset = {};
        }
    }
    emit pressedChanged();
    return true;
}

void MixerSliderItem::updateDrag(QPointF point) {
    if (m_warpPending && (point - m_warpPoint).manhattanLength() <= 1)
        return;
    m_warpPending = false;
    const auto value = positionAt(point + m_offset);
    if (!qFuzzyCompare(m_position, value)) {
        m_canTap = false;
        m_warpPressTime.reset();
        setPositionValue(value);
        emit previewed(value);
    }
}

void MixerSliderItem::finishDrag() {
    if (!m_pressed)
        return;
    m_warpPending = false;
    m_pressed = false;
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    emit pressedChanged();
    commit(m_position);
}

void MixerSliderItem::mousePressEvent(QMouseEvent *event) {
    const auto previous = std::exchange(m_warpPressTime, std::nullopt);
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    const bool mouse = event->pointingDevice()->type() == QInputDevice::DeviceType::Mouse;
    const auto *hints = QGuiApplication::styleHints();
    const auto atWarpPoint = [&](QPointF point) {
        const auto delta = point - m_warpPoint;
        return std::max(qAbs(delta.x()), qAbs(delta.y())) <= hints->mouseDoubleClickDistance();
    };
    // Warping the cursor beyond the system double-click distance cancels
    // Qt's click pair. A second press at the warped thumb still counts.
    if (mouse && previous &&
        event->timestamp() - *previous < ulong(hints->mouseDoubleClickInterval()) &&
        atWarpPoint(event->position()) && (m_kind == Pan || thumbRect().contains(event->position()))) {
        resetValue();
        event->accept();
        return;
    }
    const bool accepted = beginDrag(event->position(), fromTouch(event));
    if (accepted && mouse && m_warpPending && !atWarpPoint(event->position()))
        m_warpPressTime = event->timestamp();
    event->setAccepted(accepted);
}

void MixerSliderItem::mouseMoveEvent(QMouseEvent *event) {
    if (m_pressed)
        updateDrag(event->position());
    event->setAccepted(m_pressed);
}

void MixerSliderItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        finishDrag();
        event->accept();
    }
}

void MixerSliderItem::touchEvent(QTouchEvent *event) {
    if (event->type() == QEvent::TouchCancel || event->points().size() != 1) {
        touchUngrabEvent();
        event->accept();
        return;
    }
    const auto &point = event->points().first();
    const auto position = point.position();
    const auto *hints = QGuiApplication::styleHints();
    if (point.state() == QEventPoint::Pressed) {
        m_touchId = point.id();
        m_warpPressTime.reset();
        m_touchStart = position;
        m_touchPressTime.start();
        const bool secondTap =
            m_previousTap.isValid() &&
            m_previousTap.elapsed() <= hints->mouseDoubleClickInterval() &&
            (position - m_tapPosition).manhattanLength() <= hints->touchDoubleTapDistance();
        m_previousTap.invalidate();
        m_canTap = !secondTap;
        if (secondTap)
            resetValue();
        else
            beginDrag(position, true);
    } else if (point.id() == m_touchId) {
        if ((position - m_touchStart).manhattanLength() > hints->startDragDistance())
            m_canTap = false;
        if (point.state() == QEventPoint::Updated && m_pressed)
            updateDrag(position);
        if (point.state() == QEventPoint::Released) {
            finishDrag();
            if (m_canTap && m_touchPressTime.elapsed() <= hints->mouseDoubleClickInterval()) {
                m_tapPosition = position;
                m_previousTap = m_touchPressTime;
            }
            m_canTap = false;
            m_touchId = -1;
        }
    }
    event->accept();
}

void MixerSliderItem::touchUngrabEvent() {
    if (m_touchId < 0)
        return;
    m_previousTap.invalidate();
    m_touchId = -1;
    m_canTap = false;
    cancel();
}

void MixerSliderItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton &&
        (m_kind == Pan || fromTouch(event) || thumbRect().contains(event->position()))) {
        resetValue();
        event->accept();
    } else {
        event->ignore();
    }
}

void MixerSliderItem::cancel() {
    if (!m_pressed)
        return;
    m_warpPressTime.reset();
    m_warpPending = false;
    m_pressed = false;
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    const bool changed = !qFuzzyCompare(m_position, m_value);
    setPositionValue(m_value);
    emit pressedChanged();
    if (changed)
        emit previewCancelled();
}

void MixerSliderItem::mouseUngrabEvent() {
    cancel();
}

void MixerSliderItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if ((change == ItemSceneChange && !data.window) ||
        (change == ItemVisibleHasChanged && !data.boolValue))
        cancel();
}

void MixerSliderItem::keyPressEvent(QKeyEvent *event) {
    switch (event->key()) {
        case Qt::Key_Escape:
            if (!m_pressed) {
                QQuickItem::keyPressEvent(event);
                return;
            }
            cancel();
            break;
        case Qt::Key_Left:
        case Qt::Key_Down:
            step(-1);
            break;
        case Qt::Key_Right:
        case Qt::Key_Up:
            step(1);
            break;
        case Qt::Key_Home:
            commit(m_kind == Gain ? minGain : -1);
            break;
        case Qt::Key_End:
            commit(m_kind == Gain ? maxGain : 1);
            break;
        default:
            QQuickItem::keyPressEvent(event);
            return;
    }
    event->accept();
}
