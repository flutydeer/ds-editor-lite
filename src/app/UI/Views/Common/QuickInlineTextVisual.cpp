#include "QuickInlineTextVisual.h"

#include "UI/Utils/ScreenTextImage.h"
#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>
#include <QStyle>
#include <QStyleHints>
#include <QTextLayout>
#include <QtGui/private/qcssutil_p.h>
#include <algorithm>

namespace {
    class TextImageNode final : public QSGNode {
    public:
        explicit TextImageNode(QQuickWindow *window) : image(window->createImageNode()) {
            image->setOwnsTexture(true);
            image->setFiltering(QSGTexture::Nearest);
            appendChildNode(image);
        }
        QSGImageNode *const image;
        qint64 key = 0;
    };

    void drawField(QPainter &painter, const QSize &size, const QuickInlineTextEdit::Style &style) {
        const int radius = qRound(style.radius);
        const int endRadius = style.rightRadius < 0 ? radius : qRound(style.rightRadius);
        const int edge = style.fullBorder;
        const QRect box(QPoint{}, size);
        const qreal x = edge * 0.5, top = edge * 0.5, bottom = size.height() - 0.5;
        const qreal right = size.width() - x;
        const qreal rx = qMax(0.0, radius - x);
        const qreal ryTop = qMax(0.0, radius - top), ryBottom = qMax(0.0, radius - 0.5);
        const qreal endX = qMax(0.0, endRadius - x);
        const qreal endTop = qMax(0.0, endRadius - top), endBottom = qMax(0.0, endRadius - 0.5);
        QPainterPath background;
        background.moveTo(x + rx, top);
        background.lineTo(right - endX, top);
        background.arcTo(right - 2 * endX, top, 2 * endX, 2 * endTop, 90, -90);
        background.lineTo(right, bottom - endBottom);
        background.arcTo(right - 2 * endX, bottom - 2 * endBottom, 2 * endX, 2 * endBottom, 0, -90);
        background.lineTo(x + rx, bottom);
        background.arcTo(x, bottom - 2 * ryBottom, 2 * rx, 2 * ryBottom, 270, -90);
        background.lineTo(x, top + ryTop);
        background.arcTo(x, top, 2 * rx, 2 * ryTop, 180, -90);
        background.closeSubpath();
        painter.setRenderHint(QPainter::Antialiasing);
        if (radius > 0 || endRadius > 0)
            painter.fillPath(background, style.background);
        else
            painter.fillRect(box, style.background);
        QCss::BorderStyle styles[4];
        QBrush colors[4];
        QSize radii[4];
        int borders[4];
        for (int i = 0; i < 4; ++i) {
            borders[i] = (style.fullBorder || i == QCss::BottomEdge) ? 1 : 0;
            styles[i] = borders[i] ? QCss::BorderStyle_Solid : QCss::BorderStyle_None;
            colors[i] =
                i == QCss::BottomEdge || !style.outline.isValid() ? style.underline : style.outline;
            const int corner =
                i == QCss::TopRightCorner || i == QCss::BottomRightCorner ? endRadius : radius;
            radii[i] = QSize(corner, corner);
        }
        qDrawBorder(&painter, box, styles, borders, colors, radii);
    }
}

QuickInlineTextVisual::QuickInlineTextVisual(QQuickItem *host, QQuickItem *field)
    : QQuickItem(host), m_field(field) {
    setFlag(ItemHasContents);
    setZ(field->z() + 1);
    setVisible(false);
    connect(field, SIGNAL(textChanged()), this, SLOT(refresh()));
    connect(field, SIGNAL(selectionStartChanged()), this, SLOT(refresh()));
    connect(field, SIGNAL(selectionEndChanged()), this, SLOT(refresh()));
    connect(field, SIGNAL(cursorPositionChanged()), this, SLOT(refresh()));
    connect(field, SIGNAL(preeditTextChanged()), this, SLOT(refresh()));
    connect(field, &QQuickItem::activeFocusChanged, this, &QuickInlineTextVisual::refresh);
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_cursorLit = !m_cursorLit;
        polish();
        update();
    });
}

void QuickInlineTextVisual::configure(const QFont &font, const QuickInlineTextEdit::Style &style) {
    m_font = font;
    m_style = style;
    m_scroll = 0;
    m_composition.clear();
    refresh();
}

void QuickInlineTextVisual::refresh() {
    m_cursorLit = true;
    const int period = QGuiApplication::styleHints()->cursorFlashTime();
    if (isVisible() && m_field->hasActiveFocus() && period >= 2)
        m_blink.start(period / 2);
    else
        m_blink.stop();
    polish();
    update();
}

void QuickInlineTextVisual::setComposition(const QInputMethodEvent &event) {
    m_composition = event.attributes();
    refresh();
}

void QuickInlineTextVisual::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    polish();
    update();
}

void QuickInlineTextVisual::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemVisibleHasChanged || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        refresh();
}

void QuickInlineTextVisual::updatePolish() {
    if (!isVisible() || !window() || size().isEmpty())
        return;
    const qreal dpr = float(window()->effectiveDevicePixelRatio());
    QPoint renderOffset;
    QQuickRenderControl::renderWindowFor(window(), &renderOffset);
    const auto scene = mapToScene({});
    const auto abs = (scene + renderOffset) * dpr;
    const auto snapped = abs.toPoint();
    const auto phase = abs - snapped;
    const auto span = (abs + QPointF(width(), height()) * dpr).toPoint() - snapped;
    const QSize pixels(span.x(), span.y());
    if (pixels.isEmpty())
        return;
    QPointF surfaceOrigin = QPointF(renderOffset) * dpr;
    // The software scene is copied into the widget backing store at an integer pixel.
    if (window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
        surfaceOrigin = surfaceOrigin.toPoint();
    m_rect = QRectF((QPointF(snapped) - surfaceOrigin) / dpr - scene, QSizeF(pixels) / dpr);
    m_image = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
    m_image.fill(Qt::transparent);
    m_image.setDevicePixelRatio(dpr);
    const QTransform originTransform = QTransform::fromTranslate(phase.x() / dpr, phase.y() / dpr);
    QPainter surface(&m_image);
    surface.setTransform(originTransform);
    const auto pixelsFromItem = surface.deviceTransform();
    drawField(surface, size().toSize(), m_style);
    surface.end();

    const auto value = m_field->property("text").toString();
    const auto preedit = m_field->property("preeditText").toString();
    const int cursor = m_field->property("cursorPosition").toInt();
    const int start = m_field->property("selectionStart").toInt();
    const int end = m_field->property("selectionEnd").toInt();
    QTextLayout layout(value, m_font);
    QTextOption option;
    option.setTextDirection(value.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight);
    option.setFlags(QTextOption::IncludeTrailingSpaces);
    layout.setTextOption(option);
    int compositionCursor = cursor;
    bool showCursor = true;
    if (!preedit.isEmpty()) {
        layout.setPreeditArea(cursor, preedit);
        QList<QTextLayout::FormatRange> formats;
        for (const auto &attr : m_composition) {
            if (attr.type == QInputMethodEvent::TextFormat)
                formats.append({cursor + attr.start, attr.length,
                                attr.value.value<QTextFormat>().toCharFormat()});
            else if (attr.type == QInputMethodEvent::Cursor) {
                compositionCursor += attr.start;
                showCursor = attr.length != 0;
            }
        }
        layout.setFormats(formats);
    }
    layout.beginLayout();
    const auto line = layout.createLine();
    layout.endLayout();
    if (!line.isValid())
        return;
    const int edge = m_style.fullBorder;
    const int inset = qRound(m_style.horizontalPadding) + edge;
    const QRect content = QRect(QPoint{}, size().toSize()).adjusted(inset, edge, -inset, -1);
    const int available = qMax(1, content.width() - 4);
    const int used = qRound(line.naturalTextWidth()) + 1;
    const int cursorX = qRound(line.cursorToX(compositionCursor));
    if (used <= available) {
        if (m_style.horizontalAlignment.testFlag(Qt::AlignHCenter))
            m_scroll = (used - available) / 2;
        else if (m_style.horizontalAlignment.testFlag(Qt::AlignRight) ||
                 (!m_style.horizontalAlignment && value.isRightToLeft()))
            m_scroll = used - available + 1;
        else
            m_scroll = 0;
    } else {
        const int lower = qMax(0, cursorX - available + 1);
        const int upper = qMax(lower, qMin(cursorX, used - available + 1));
        m_scroll = std::clamp(m_scroll, lower, upper);
    }
    const QFontMetrics fm(m_font);
    const int height = qMax(fm.height(), fm.boundingRect(value + preedit).height());
    const QPoint origin(content.x() + 2 - m_scroll, content.y() + (content.height() - height + 1) / 2 +
                          fm.ascent() - qRound(line.ascent()));
    ScreenTextImage text(QImage(pixels, QImage::Format_RGB32));
    text.setDevicePixelRatio(dpr);
    text.fill(m_style.background);
    QPainter painter(&text);
    // Text layout aligns carets differently under a scaled world transform.
    // Both surfaces carry the display DPR directly, like the native backing store.
    painter.setTransform(originTransform);
    painter.setPen(m_style.foreground);
    painter.setClipRect(content);
    QList<QTextLayout::FormatRange> selection;
    if (start < end) {
        QTextCharFormat colors;
        colors.setBackground(m_style.selection);
        colors.setForeground(m_style.selectedText);
        selection.append({start, end - start, colors});
    }
    layout.draw(&painter, origin, selection);
    const auto *style = QApplication::style();
    if (m_cursorLit && showCursor && m_field->hasActiveFocus() &&
        (start == end || style->styleHint(QStyle::SH_BlinkCursorWhenTextSelected)))
        layout.drawCursor(&painter, origin, compositionCursor,
                          style->pixelMetric(QStyle::PM_TextCursorWidth));
    painter.end();
    const QRect textPixels =
        pixelsFromItem.mapRect(QRectF(content)).toRect().intersected(m_image.rect());
    m_image.setDevicePixelRatio(1);
    // The text area can end inside an antialiased border pixel at a fractional scale.
    // Only copy ink, selection and caret pixels from the opaque display glyph surface.
    const QRgb background = m_style.background.rgb();
    for (int y = textPixels.top(); y <= textPixels.bottom(); ++y) {
        const auto *source = reinterpret_cast<const QRgb *>(text.constScanLine(y));
        auto *target = reinterpret_cast<QRgb *>(m_image.scanLine(y));
        for (int x = textPixels.left(); x <= textPixels.right(); ++x) {
            if (source[x] != background)
                target[x] = source[x];
        }
    }
}

QSGNode *QuickInlineTextVisual::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<TextImageNode *>(old);
    if (m_image.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new TextImageNode(window());
    if (node->key != m_image.cacheKey()) {
        if (auto *texture = window()->createTextureFromImage(m_image)) {
            node->image->setTexture(texture);
            node->key = m_image.cacheKey();
        }
    }
    node->image->setRect(m_rect);
    return node;
}
