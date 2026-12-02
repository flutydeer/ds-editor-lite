#include "PianoKeyboardItem.h"
#include "UI/Utils/ScreenTextImage.h"

#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEngine>
#include <QPixmap>
#include <QQuickWindow>
#include <QWheelEvent>

#include <cmath>
#include <algorithm>
#include <utility>

PianoKeyboardItem::PianoKeyboardItem(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_keyboardFont(QGuiApplication::font()) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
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
        updateKey(m_hoveredKeyIndex);
        m_hoveredKeyIndex = key;
        updateKey(key);
    }
}

void PianoKeyboardItem::hoverAt(const QPointF &position) {
    setHoveredKeyIndex(contains(position) ? keyAtPosition(position) : -1);
}

void PianoKeyboardItem::setHeldKey(int key, bool held) {
    if (key < 0 || key > 127 || m_heldKeys.contains(key) == held)
        return;
    if (held)
        m_heldKeys.insert(key);
    else
        m_heldKeys.remove(key);
    updateKey(key);
}

void PianoKeyboardItem::clearHeldKeys() {
    for (const auto key : std::as_const(m_heldKeys))
        updateKey(key);
    m_heldKeys.clear();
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

void PianoKeyboardItem::drawKeyLabel(QPainter &painter, const QRectF &rect,
                                     Qt::Alignment alignment, const QString &label) const {
    const auto bounds = painter.boundingRect(rect, alignment, label).adjusted(-1, -1, 1, 1);
    if (painter.hasClipping() && !painter.clipBoundingRect().intersects(bounds))
        return;
    const auto transform = painter.deviceTransform();
    const auto *device = painter.device();
    const auto pixels = transform.mapRect(bounds).toAlignedRect().intersected(
        {0, 0, device->width(), device->height()});
    if (pixels.isEmpty())
        return;

    // Native subpixel text uses the RGB backdrop under the glyph. Only copy the label's
    // pixels from the CPU paint device. Rounded, translucent key edges retain their alpha.
    QImage patch;
    if (device->devType() == QInternal::Image)
        patch = static_cast<const QImage *>(device)->copy(pixels);
    else if (device->devType() == QInternal::Pixmap &&
             painter.paintEngine()->type() == QPaintEngine::Raster)
        patch = static_cast<const QPixmap *>(device)->copy(pixels).toImage();
    bool opaque = !patch.isNull();
    if (opaque && patch.hasAlphaChannel()) {
        patch.convertTo(QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < patch.height() && opaque; ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(patch.constScanLine(y));
            opaque = std::all_of(row, row + patch.width(),
                                 [](QRgb pixel) { return qAlpha(pixel) == 255; });
        }
    }
    if (!opaque) {
        painter.drawText(rect, alignment, label);
        return;
    }

    patch.convertTo(QImage::Format_RGB32);
    ScreenTextImage labelPixels(std::move(patch));
    labelPixels.setDevicePixelRatio(1);
    QPainter text(&labelPixels);
    text.setRenderHints(painter.renderHints());
    text.setFont(painter.font());
    text.setPen(painter.pen());
    text.setTransform(transform * QTransform::fromTranslate(-pixels.x(), -pixels.y()));
    text.drawText(rect, alignment, label);
    text.end();
    painter.drawImage(transform.inverted().mapRect(QRectF(pixels)), labelPixels);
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
    painter->setFont(m_keyboardFont);
    painter->setRenderHint(QPainter::Antialiasing);
    paintKeyboard(*painter);
}

void PianoKeyboardItem::hoverEnterEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PianoKeyboardItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PianoKeyboardItem::hoverLeaveEvent(QHoverEvent *) {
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
    updateKey(previous);
    updateKey(key);
}

void PianoKeyboardItem::updateKey(int key) {
    if (key < 0 || key > 127)
        return;
    const auto rect = keyBounds(key).intersected(boundingRect());
    if (!rect.isEmpty())
        update(rect.adjusted(-1, -1, 1, 1).toAlignedRect());
}

void PianoKeyboardItem::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    emit pointerPressed();
    setPressedKey(keyAtPosition(event->position()));
    event->accept();
}

void PianoKeyboardItem::mouseMoveEvent(QMouseEvent *event) {
    const auto key = contains(event->position()) ? keyAtPosition(event->position()) : -1;
    setHoveredKeyIndex(key);
    if (event->buttons() & Qt::LeftButton)
        setPressedKey(key);
}

void PianoKeyboardItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton)
        setPressedKey(-1);
}

void PianoKeyboardItem::mouseUngrabEvent() {
    setPressedKey(-1);
}

void PianoKeyboardItem::cancelPointer() {
    setPressedKey(-1);
    setHoveredKeyIndex(-1);
}

void PianoKeyboardItem::wheelEvent(QWheelEvent *event) {
    event->ignore();
    emit wheelScroll(event);
}

void PianoKeyboardItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickPaintedItem::itemChange(change, data);
    if ((change == ItemVisibleHasChanged && !data.boolValue) ||
        (change == ItemSceneChange && !data.window))
        cancelPointer();
}
