#include "PianoRollKeyboardItem.h"

#include "UI/Controls/PianoPaintUtils.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/ScreenTextImage.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"

#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"

#include <TalcsMidi/MidiMessage.h>
#include <TalcsMidi/MidiMessageIntegrator.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QGuiApplication>
#include <QPainter>
#include <QQuickWindow>
#include <QSGTransformNode>

namespace {
    // Rounded corner of the key bed; the rects overhang the item edges by this
    // much so the rounding only shows on the inner side.
    constexpr auto keyRadius = 4.0;
    constexpr auto hoverAlpha = 128;
    constexpr auto pressedAlpha = 200;
}

PianoRollKeyboardItem::PianoRollKeyboardItem(QQuickItem *parent) : PianoKeyboardItem(parent) {
    setImplicitWidth(ClipEditorGlobal::pianoKeyboardWidth);
    setAcceptTouchEvents(true);
    setKeepTouchGrab(true);
    setSmooth(false);
    setFlag(ItemObservesViewport);
    connect(this, &PianoKeyboardItem::noteOn, this, [](int key) {
        if (auto *integrator = AudioSystem::midiSystem()->integrator())
            integrator->messageCallback(talcs::MidiMessage::noteOn(1, key, 0.8f));
    });
    connect(this, &PianoKeyboardItem::noteOff, this, [](int key) {
        if (auto *integrator = AudioSystem::midiSystem()->integrator())
            integrator->messageCallback(talcs::MidiMessage::noteOff(1, key));
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &PianoRollKeyboardItem::updateAppearance);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            [this] { setKeyboardFont(QGuiApplication::font()); });
    connect(this, &QQuickItem::windowChanged, this, &PianoRollKeyboardItem::bindWindow);
    bindWindow(window());
    updateAppearance();
}

PianoRollKeyboardItem::~PianoRollKeyboardItem() {
    disconnect(this, &QQuickItem::windowChanged, this, &PianoRollKeyboardItem::bindWindow);
    bindWindow(nullptr);
}

void PianoRollKeyboardItem::setTrackColorIndex(int index) {
    m_trackColorIndex = index;
    setHighlightColor(AppColorPalette::instance()->keyHighlight(index));
}

void PianoRollKeyboardItem::updateAppearance() {
    const auto *theme = ThemeManager::instance();
    setWhiteKeyColor(theme->semanticColor(QStringLiteral("piano.key.white")));
    setBlackKeyColor(theme->semanticColor(QStringLiteral("piano.key.black")));
    setDividerColor(theme->semanticColor(QStringLiteral("piano.key.divider")));
    setHighlightColor(AppColorPalette::instance()->keyHighlight(m_trackColorIndex));
}

void PianoRollKeyboardItem::bindWindow(QQuickWindow *window) {
    if (m_inputWindow)
        m_inputWindow->removeEventFilter(this);
    cancelPointer();
    m_inputWindow = window;
    if (m_inputWindow)
        m_inputWindow->installEventFilter(this);
}

bool PianoRollKeyboardItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_inputWindow && (event->type() == QEvent::Leave ||
                                     event->type() == QEvent::Hide ||
                                     event->type() == QEvent::WindowDeactivate))
        cancelPointer();
    return PianoKeyboardItem::eventFilter(watched, event);
}

double PianoRollKeyboardItem::pixelsPerBlackKey() const {
    return height() / (m_top - m_bottom);
}

double PianoRollKeyboardItem::pixelsPerWhiteKey() const {
    return pixelsPerBlackKey() * 12 / 7;
}

double PianoRollKeyboardItem::blackKeyY(const double key) const {
    return height() * (key - m_top) / (m_bottom - m_top);
}

double PianoRollKeyboardItem::closestBlackKeyY(const double key) const {
    const auto remain = static_cast<int>(key) % 12;
    const auto bIndex = key + 12 - remain - 1;
    return blackKeyY(bIndex);
}

double PianoRollKeyboardItem::whiteKeyY(const double key) const {
    static constexpr int whiteIndexInOctave[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
    const auto index = qMax(whiteIndexInOctave[static_cast<int>(key) % 12], 0);
    return closestBlackKeyY(key) + (6 - index) * pixelsPerWhiteKey();
}

QRectF PianoRollKeyboardItem::keyBounds(int key) const {
    if (m_top <= m_bottom)
        return {};
    if (PianoPaintUtils::isWhiteKey(key))
        return {-keyRadius, whiteKeyY(key), width() + keyRadius, pixelsPerWhiteKey()};
    return {-keyRadius, blackKeyY(key), width() * 0.6 + keyRadius, pixelsPerBlackKey()};
}

void PianoRollKeyboardItem::itemChange(ItemChange change, const ItemChangeData &data) {
    PianoKeyboardItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemTransformHasChanged)
        update();
}

QSGNode *PianoRollKeyboardItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) {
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

QPointF PianoRollKeyboardItem::textureOffset() const {
    const auto dpr = window()->effectiveDevicePixelRatio();
    const auto origin = mapToScene({}) * dpr;
    return (QPointF(origin.toPoint()) - origin) / dpr;
}

void PianoRollKeyboardItem::paintKeyboard(QPainter &painter) const {
    if (m_top <= m_bottom || height() <= 0)
        return;
    painter.translate(-textureOffset());
    const auto prevKeyIndex = static_cast<int>(m_top) + 1;
    const auto prevWhiteKeyIndex =
        PianoPaintUtils::isWhiteKey(prevKeyIndex) ? prevKeyIndex : prevKeyIndex + 1;

    QPen pen;
    pen.setWidthF(penWidth);

    for (int i = prevWhiteKeyIndex; i >= 0 && i > m_bottom - 1; i--) {
        if (!PianoPaintUtils::isWhiteKey(i))
            continue;

        const auto y = whiteKeyY(i);
        painter.setBrush(m_whiteKeyColor);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(QRectF(-keyRadius, y, width() + keyRadius, pixelsPerWhiteKey()),
                                keyRadius, keyRadius);

        pen.setColor(m_dividerColor);
        painter.setPen(pen);
        painter.drawLine(QLineF(0, y, width() - keyRadius + 1, y));
    }

    // White-key highlights stay under the black keys, so an overlapping black
    // key keeps its own colour.
    if (m_hoveredKeyIndex >= 0 && PianoPaintUtils::isWhiteKey(m_hoveredKeyIndex) &&
        m_hoveredKeyIndex != m_pressedKeyIndex)
        drawWhiteKeyOverlay(painter, m_hoveredKeyIndex, hoverAlpha);
    if (m_pressedKeyIndex >= 0 && PianoPaintUtils::isWhiteKey(m_pressedKeyIndex))
        drawWhiteKeyOverlay(painter, m_pressedKeyIndex, pressedAlpha);

    for (int i = prevKeyIndex; i > m_bottom; i--) {
        if (PianoPaintUtils::isWhiteKey(i))
            continue;

        const auto y = blackKeyY(i);
        painter.setBrush(m_blackKeyColor);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(
            QRectF(-keyRadius, y, width() / 5.0 * 3 + keyRadius, pixelsPerBlackKey()), keyRadius,
            keyRadius);
    }

    for (int i = prevWhiteKeyIndex; i >= 0 && i > m_bottom - 1; i--) {
        if (!PianoPaintUtils::isWhiteKey(i) || i % 12 != 0)
            continue;

        const auto y = whiteKeyY(i);
        auto textRect = QRectF(6, y, width() - keyRadius - 6, pixelsPerWhiteKey());
        const auto fontMetrics = painter.fontMetrics();
        if (textRect.height() > fontMetrics.height()) {
            pen.setColor(m_blackKeyColor);
            painter.setPen(pen);
            ScreenTextImage::drawText(painter, textRect, Qt::AlignVCenter | Qt::AlignRight,
                                      PianoPaintUtils::noteName(i));
        }
    }

    // Black-key highlights go last: they have to cover the labels and the white
    // keys they overlap.
    if (m_hoveredKeyIndex >= 0 && !PianoPaintUtils::isWhiteKey(m_hoveredKeyIndex) &&
        m_hoveredKeyIndex != m_pressedKeyIndex)
        drawBlackKeyOverlay(painter, m_hoveredKeyIndex, hoverAlpha);
    if (m_pressedKeyIndex >= 0 && !PianoPaintUtils::isWhiteKey(m_pressedKeyIndex))
        drawBlackKeyOverlay(painter, m_pressedKeyIndex, pressedAlpha);
}

void PianoRollKeyboardItem::drawWhiteKeyOverlay(QPainter &painter, const int keyIndex,
                                            const int alpha) const {
    painter.setBrush(overlayColor(alpha));
    painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(
        QRectF(-keyRadius, whiteKeyY(keyIndex), width() + keyRadius, pixelsPerWhiteKey()),
        keyRadius, keyRadius);
}

void PianoRollKeyboardItem::drawBlackKeyOverlay(QPainter &painter, const int keyIndex,
                                            const int alpha) const {
    painter.setBrush(overlayColor(alpha));
    painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(
        QRectF(-keyRadius, blackKeyY(keyIndex), width() / 5.0 * 3 + keyRadius, pixelsPerBlackKey()),
        keyRadius, keyRadius);
}

int PianoRollKeyboardItem::keyAtPosition(const QPointF &pos) const {
    const auto x = pos.x();
    const auto y = pos.y();
    if (m_top <= m_bottom || height() <= 0 || y < 0 || y > height())
        return -1;

    const auto prevKeyIndex = static_cast<int>(m_top) + 1;
    const auto blackKeyWidth = width() / 5.0 * 3;

    // Black keys only occupy the leading part of the row; a point beyond that
    // belongs to the white key underneath.
    if (x >= 0 && x < blackKeyWidth) {
        for (int i = prevKeyIndex; i > m_bottom; i--) {
            if (PianoPaintUtils::isWhiteKey(i))
                continue;
            const auto keyY = blackKeyY(i);
            if (y >= keyY && y < keyY + pixelsPerBlackKey())
                return i;
        }
    }

    const auto prevWhiteKeyIndex =
        PianoPaintUtils::isWhiteKey(prevKeyIndex) ? prevKeyIndex : prevKeyIndex + 1;
    for (int i = prevWhiteKeyIndex; i >= 0 && i > m_bottom - 1; i--) {
        if (!PianoPaintUtils::isWhiteKey(i))
            continue;
        const auto keyY = whiteKeyY(i);
        if (y >= keyY && y < keyY + pixelsPerWhiteKey())
            return i;
    }

    // Fractional ranges leave slivers between the last key and the edge.
    const auto ratio = y / height();
    return static_cast<int>(m_top - ratio * (m_top - m_bottom));
}
