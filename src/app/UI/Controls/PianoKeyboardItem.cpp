#include "PianoKeyboardItem.h"

#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickWindow>
#include <QSGTransformNode>
#include <QTouchEvent>
#include <QWheelEvent>

#include <cmath>

PianoKeyboardItem::PianoKeyboardItem(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_keyboardFont(QGuiApplication::font()) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setKeepMouseGrab(true);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    setSmooth(false);
    setFlag(ItemObservesViewport);
}

PianoKeyboardItem::~PianoKeyboardItem() {
    if (m_pressedKeyIndex >= 0)
        emit noteOff(m_pressedKeyIndex);
}

QColor PianoKeyboardItem::whiteKeyColor() const {
    return m_whiteKeyColor;
}

void PianoKeyboardItem::setWhiteKeyColor(const QColor &color) {
    m_whiteKeyColor = color;
    update();
}

QColor PianoKeyboardItem::blackKeyColor() const {
    return m_blackKeyColor;
}

void PianoKeyboardItem::setBlackKeyColor(const QColor &color) {
    m_blackKeyColor = color;
    update();
}

QColor PianoKeyboardItem::dividerColor() const {
    return m_dividerColor;
}

void PianoKeyboardItem::setDividerColor(const QColor &color) {
    m_dividerColor = color;
    update();
}

void PianoKeyboardItem::setHighlightColor(const QColor &color) {
    m_highlightColor = color;
    update();
}

void PianoKeyboardItem::setKeyboardFont(const QFont &font) {
    m_keyboardFont = font;
    update();
}

void PianoKeyboardItem::setHoveredKeyIndex(int key) {
    if (key < 0 || key > 127)
        key = -1;
    if (m_hoveredKeyIndex != key) {
        m_hoveredKeyIndex = key;
        // A partial update can narrow a pending redraw of a new or resized key bed.
        update();
    }
}

void PianoKeyboardItem::hoverAt(const QPointF &position) {
    if (m_touchId < 0)
        setHoveredKeyIndex(contains(position) ? keyAtPosition(position) : -1);
}

void PianoKeyboardItem::setHeldKey(int key, bool held) {
    if (key < 0 || key > 127 || m_heldKeys.contains(key) == held)
        return;
    if (held)
        m_heldKeys.insert(key);
    else
        m_heldKeys.remove(key);
    update();
}

void PianoKeyboardItem::clearHeldKeys() {
    if (m_heldKeys.isEmpty())
        return;
    m_heldKeys.clear();
    update();
}

bool PianoKeyboardItem::isKeyHeld(int key) const {
    return m_heldKeys.contains(key);
}

void PianoKeyboardItem::setKeyRange(double top, double bottom) {
    if (!std::isfinite(top) || !std::isfinite(bottom) || (m_top == top && m_bottom == bottom))
        return;
    m_top = top;
    m_bottom = bottom;
    keyRangeChanged();
    update();
}

void PianoKeyboardItem::keyRangeChanged() {
}

QColor PianoKeyboardItem::overlayColor(int alpha) const {
    auto color = m_highlightColor;
    color.setAlpha(alpha);
    return color;
}

void PianoKeyboardItem::paint(QPainter *painter) {
    // The texture dimensions round to whole pixels independently on each axis.
    // Keep key edges and font hinting at the screen's uniform device scale.
    if (window() && textureSize().isEmpty()) {
        const auto dpr = window()->effectiveDevicePixelRatio();
        const auto transform = painter->deviceTransform();
        if (!qFuzzyCompare(float(dpr), float(transform.m11())) ||
            !qFuzzyCompare(float(dpr), float(transform.m22())))
            painter->scale(dpr / transform.m11(), dpr / transform.m22());
    }
    painter->translate(-textureOffset());
    painter->setFont(m_keyboardFont);
    painter->setRenderHint(QPainter::Antialiasing);
    paintKeyboard(*painter);
}

QSGNode *PianoKeyboardItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) {
    auto *root = static_cast<QSGTransformNode *>(oldNode);
    auto *keys = QQuickPaintedItem::updatePaintNode(root ? root->firstChild() : nullptr, data);
    if (!keys) {
        delete root;
        return nullptr;
    }
    if (!root) {
        root = new QSGTransformNode;
        root->appendChildNode(keys);
    }
    // Snap the texture to device pixels. Painting with the inverse offset preserves the
    // coverage of key edges at their logical positions.
    const auto offset = textureOffset();
    QMatrix4x4 alignment;
    alignment.translate(offset.x(), offset.y());
    root->setMatrix(alignment);
    return root;
}

QPointF PianoKeyboardItem::textureOffset() const {
    if (!window())
        return {};
    const auto dpr = window()->effectiveDevicePixelRatio();
    const auto origin = mapToScene({}) * dpr;
    return (QPointF(origin.toPoint()) - origin) / dpr;
}

void PianoKeyboardItem::hoverEnterEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PianoKeyboardItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PianoKeyboardItem::hoverLeaveEvent(QHoverEvent *) {
    if (m_touchId < 0)
        cancelPointer();
}

void PianoKeyboardItem::setPressedKey(int key) {
    if (key < 0 || key > 127)
        key = -1;
    if (key == m_pressedKeyIndex)
        return;
    const auto previous = m_pressedKeyIndex;
    m_pressedKeyIndex = key;
    if (previous >= 0)
        emit noteOff(previous);
    if (key >= 0)
        emit noteOn(key);
    update();
}

void PianoKeyboardItem::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton || m_touchId >= 0) {
        event->ignore();
        return;
    }
    setPressedKey(keyAtPosition(event->position()));
    event->accept();
}

void PianoKeyboardItem::mouseMoveEvent(QMouseEvent *event) {
    if (m_touchId >= 0)
        return;
    const auto key = contains(event->position()) ? keyAtPosition(event->position()) : -1;
    setHoveredKeyIndex(key);
    if (event->buttons() & Qt::LeftButton)
        setPressedKey(key);
}

void PianoKeyboardItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_touchId < 0)
        setPressedKey(-1);
}

void PianoKeyboardItem::mouseUngrabEvent() {
    if (m_touchId < 0)
        setPressedKey(-1);
}

void PianoKeyboardItem::touchEvent(QTouchEvent *event) {
    if (event->deviceType() != QInputDevice::DeviceType::TouchScreen) {
        event->ignore();
        return;
    }
    if (event->type() == QEvent::TouchCancel) {
        touchUngrabEvent();
        return;
    }

    for (const auto &point : event->points()) {
        if (m_touchId < 0 && point.state() == QEventPoint::Pressed) {
            m_touchId = point.id();
            setHoveredKeyIndex(-1);
            setPressedKey(keyAtPosition(point.position()));
            break;
        }
        if (point.id() != m_touchId)
            continue;
        if (point.state() == QEventPoint::Updated) {
            const auto position = point.position();
            setPressedKey(contains(position) ? keyAtPosition(position) : -1);
        } else if (point.state() == QEventPoint::Released) {
            touchUngrabEvent();
        }
        break;
    }
    event->accept();
}

void PianoKeyboardItem::touchUngrabEvent() {
    if (m_touchId >= 0)
        cancelPointer();
}

void PianoKeyboardItem::cancelPointer() {
    m_touchId = -1;
    setPressedKey(-1);
    setHoveredKeyIndex(-1);
}

void PianoKeyboardItem::wheelEvent(QWheelEvent *event) {
    event->ignore();
    emit wheelScroll(event);
}

void PianoKeyboardItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickPaintedItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemTransformHasChanged)
        update();
    if ((change == ItemVisibleHasChanged && !data.boolValue) ||
        (change == ItemSceneChange && !data.window))
        cancelPointer();
}
