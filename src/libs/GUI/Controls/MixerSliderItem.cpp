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

namespace {
    constexpr double minGain = VolumeUtils::minGain, maxGain = VolumeUtils::maxGain;
    constexpr double gainExponent = 0.4;
    constexpr qreal faderInset = 20, panInset = 5;

    bool usesCursor(const QPointerEvent *event) {
        return event->deviceType() == QInputDevice::DeviceType::Mouse ||
               event->deviceType() == QInputDevice::DeviceType::TouchPad;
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
        m_tapDevice.clear();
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

bool MixerSliderItem::beginDrag(const QPointerEvent *event) {
    const auto point = event->points().constFirst().position();
    const bool canDrag = m_kind == Pan || thumbRect().contains(point);
    const bool sameDevice = m_tapDevice && m_tapDevice == event->pointingDevice();
    m_tapDevice.clear();
    if (!canDrag && event->deviceType() != QInputDevice::DeviceType::TouchScreen)
        return false;

    const bool cursor = usesCursor(event);
    const auto *hints = QGuiApplication::styleHints();
    const auto withinTapDistance = [&](QPointF origin) {
        const auto delta = point - origin;
        if (cursor)
            return std::max(qAbs(delta.x()), qAbs(delta.y())) <= hints->mouseDoubleClickDistance();
        return delta.manhattanLength() <= hints->touchDoubleTapDistance();
    };
    const auto interval = quint64(hints->mouseDoubleClickInterval());
    if (sameDevice && event->timestamp() - m_pressTime < interval &&
        withinTapDistance(m_pressPoint)) {
        resetValue();
        return true;
    }

    m_pressPoint = point;
    m_pressTime = event->timestamp();
    if (!cursor)
        m_tapDevice = event->pointingDevice();
    if (!canDrag)
        return true;

    forceActiveFocus(Qt::MouseFocusReason);
    m_pressed = true;
    m_dragStarted = false;
    const auto center = thumbCenter(m_value);
    m_offset = center - point;
    if (event->type() == QEvent::MouseButtonPress)
        setKeepMouseGrab(true);
    else
        setKeepTouchGrab(true);

    // A pen can arrive as a mouse event, but its next sample is still at the tip.
    if (cursor) {
        const auto global = mapToGlobal(center).toPoint();
        QCursor::setPos(global);
        if (QCursor::pos() == global) {
            m_pressPoint = mapFromGlobal(global);
            m_offset = {};
            // A large warp breaks Qt's native double-click pair.
            if (!withinTapDistance(m_pressPoint))
                m_tapDevice = event->pointingDevice();
        }
    }
    emit pressedChanged();
    return true;
}

void MixerSliderItem::checkTapMovement(QPointF delta) {
    if (m_tapDevice && delta.manhattanLength() > QGuiApplication::styleHints()->startDragDistance())
        m_tapDevice.clear();
}

void MixerSliderItem::updateDrag(QPointF point) {
    const auto delta = point - m_pressPoint;
    checkTapMovement(delta);
    // Ignore cursor rounding and tip jitter until the slider moves along its axis.
    if (!m_pressed || (!m_dragStarted && qAbs(m_kind == Gain ? delta.y() : delta.x()) <= 1))
        return;
    m_dragStarted = true;
    const auto value = positionAt(point + m_offset);
    if (!qFuzzyCompare(m_position, value)) {
        m_tapDevice.clear();
        setPositionValue(value);
        emit previewed(value);
    }
}

void MixerSliderItem::finishDrag(QPointF point) {
    checkTapMovement(point - m_pressPoint);
    if (!m_pressed)
        return;
    m_pressed = false;
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    emit pressedChanged();
    commit(m_position);
}

void MixerSliderItem::mousePressEvent(QMouseEvent *event) {
    event->setAccepted(event->button() == Qt::LeftButton && beginDrag(event));
}

void MixerSliderItem::mouseMoveEvent(QMouseEvent *event) {
    if (m_pressed)
        updateDrag(event->position());
    event->setAccepted(m_pressed);
}

void MixerSliderItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        finishDrag(event->position());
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
    if (point.state() == QEventPoint::Pressed) {
        m_touchId = point.id();
        beginDrag(event);
    } else if (point.id() == m_touchId) {
        if (point.state() == QEventPoint::Updated)
            updateDrag(point.position());
        if (point.state() == QEventPoint::Released) {
            finishDrag(point.position());
            m_touchId = -1;
        }
    }
    event->accept();
}

void MixerSliderItem::touchUngrabEvent() {
    if (m_touchId < 0)
        return;
    m_touchId = -1;
    cancel();
}

void MixerSliderItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton &&
        (m_kind == Pan || thumbRect().contains(event->position()))) {
        // The second pen press was already handled with the other direct contacts.
        if (usesCursor(event))
            resetValue();
        event->accept();
    } else {
        event->ignore();
    }
}

void MixerSliderItem::cancel() {
    m_tapDevice.clear();
    if (!m_pressed)
        return;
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
    if (m_pressed)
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
