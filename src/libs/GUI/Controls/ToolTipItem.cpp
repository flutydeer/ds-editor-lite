#include "ToolTipItem.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/ImageUtils.h>
#include <QAbstractTextDocumentLayout>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QTextDocument>
#include <QtGui/private/qcssutil_p.h>

#include <algorithm>
#include <cmath>

namespace {
    constexpr int shadowMargin = 16;
    constexpr int borderWidth = 1;
    constexpr int radius = 6;
    constexpr int horizontalPadding = 8 + borderWidth;
    constexpr int verticalPadding = 4 + borderWidth;

    void prepareDocument(QTextDocument &doc, const QString &text, const QFont &font) {
        doc.setDefaultFont(font);
        doc.setDocumentMargin(0);
        auto option = doc.defaultTextOption();
        option.setWrapMode(QTextOption::ManualWrap);
        doc.setDefaultTextOption(option);
        doc.setHtml(text);
    }

    QSize textSize(const QString &text, const QFont &font, bool rich) {
        if (rich) {
            QTextDocument doc;
            prepareDocument(doc, text, font);
            const auto size = doc.size();
            return {qCeil(size.width()), qCeil(size.height())};
        }
        const auto flags = text.isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft;
        return QFontMetrics(font).boundingRect(QRect(0, 0, 2000, 2000), flags, text).size();
    }

    void drawFrame(QPainter &painter, const QRect &rect, const QColor &background,
                   const QColor &border) {
        painter.save();
        painter.setClipRect(rect, Qt::IntersectClip);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath face;
        face.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                            radius - 0.5);
        painter.fillPath(face, background);
        const QCss::BorderStyle styles[] = {QCss::BorderStyle_Solid, QCss::BorderStyle_Solid,
                                            QCss::BorderStyle_Solid, QCss::BorderStyle_Solid};
        const int widths[] = {borderWidth, borderWidth, borderWidth, borderWidth};
        const QBrush colors[] = {border, border, border, border};
        const QSize curve(radius, radius);
        const QSize radii[] = {curve, curve, curve, curve};
        qDrawBorder(&painter, rect, styles, widths, colors, radii);
        painter.restore();
    }
}

ToolTipItem::ToolTipItem(QQuickItem *parent)
    : QQuickItem(parent), m_font(QGuiApplication::font()),
      m_direction(QGuiApplication::layoutDirection()) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::NoButton);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ToolTipItem::refreshTheme);
    refreshTheme();
}

void ToolTipItem::refreshTheme() {
    auto *theme = ThemeManager::instance();
    const auto palette = QGuiApplication::palette();
    const auto color = [theme](const char *key, const QColor &fallback) {
        const auto value = theme->semanticColor(QString::fromLatin1(key));
        return value.isValid() ? value : fallback;
    };
    m_background = color("tooltip.background", palette.toolTipBase().color());
    m_border = color("tooltip.border", palette.mid().color());
    m_titleColor = color("text.emphasis", palette.toolTipText().color());
    m_shortcutColor = color("text.secondary", palette.toolTipText().color());
    m_messageColor = color("tooltip.text", palette.toolTipText().color());
    m_shadowColor = color("shadow.popup", QColor(0, 0, 0, 32));
    m_shadow = {};
    layoutContent();
}

QString ToolTipItem::title() const {
    return m_title;
}

QString ToolTipItem::shortcutKey() const {
    return m_shortcut;
}

QStringList ToolTipItem::message() const {
    return m_messages;
}

void ToolTipItem::setTitle(const QString &title) {
    if (m_title == title)
        return;
    m_title = title;
    layoutContent();
}

void ToolTipItem::setShortcutKey(const QString &shortcut) {
    if (m_shortcut == shortcut)
        return;
    m_shortcut = shortcut;
    layoutContent();
}

void ToolTipItem::setMessage(const QStringList &lines) {
    if (m_messages == lines)
        return;
    m_messages = lines;
    layoutContent();
}

void ToolTipItem::setTextFont(const QFont &font) {
    if (m_font == font)
        return;
    m_font = font;
    layoutContent();
}

void ToolTipItem::setLayoutDirection(Qt::LayoutDirection direction) {
    if (m_direction == direction)
        return;
    m_direction = direction;
    layoutContent();
}

void ToolTipItem::setLayoutSpacing(int horizontal, int vertical) {
    if (m_horizontalSpacing == horizontal && m_verticalSpacing == vertical)
        return;
    m_horizontalSpacing = horizontal;
    m_verticalSpacing = vertical;
    layoutContent();
}

void ToolTipItem::layoutContent() {
    m_blocks.clear();
    const auto add = [&](const QString &text, const QFont &font, const QColor &color) {
        const bool rich = Qt::mightBeRichText(text);
        const auto size = textSize(text, font, rich);
        m_blocks.append({text, font, color, QRect({}, size), rich});
        return size;
    };
    QFont titleFont = m_font;
    titleFont.setPointSize(10);
    const auto title = add(m_title, titleFont, m_titleColor);
    const auto shortcut =
        m_shortcut.isEmpty() ? QSize(0, 0) : add(m_shortcut, m_font, m_shortcutColor);
    const int headerHeight = std::max(title.height(), shortcut.height());
    const int shortcutX = title.width() + (m_shortcut.isEmpty() ? 0 : m_horizontalSpacing);
    int contentWidth = shortcutX + shortcut.width();
    int contentHeight = headerHeight;
    m_blocks[0].rect.setHeight(headerHeight);
    if (!m_shortcut.isEmpty()) {
        m_blocks[1].rect.moveLeft(shortcutX);
        m_blocks[1].rect.setHeight(headerHeight);
    }
    if (!m_messages.isEmpty())
        contentHeight += m_verticalSpacing;
    const auto firstMessage = m_blocks.size();
    for (const auto &line : std::as_const(m_messages)) {
        const auto size = add(line, m_font, m_messageColor);
        m_blocks.last().rect.moveTop(contentHeight);
        contentWidth = std::max(contentWidth, size.width());
        contentHeight += size.height();
    }
    for (qsizetype i = 0; i < m_blocks.size(); ++i) {
        auto &rect = m_blocks[i].rect;
        if (i >= firstMessage)
            rect.setWidth(contentWidth);
        if (m_direction == Qt::RightToLeft)
            rect.moveLeft(contentWidth - rect.x() - rect.width());
        rect.translate(shadowMargin + horizontalPadding, shadowMargin + verticalPadding);
    }
    const QSize measured(contentWidth + 2 * (horizontalPadding + shadowMargin),
                         contentHeight + 2 * (verticalPadding + shadowMargin));
    if (implicitWidth() != measured.width() || implicitHeight() != measured.height()) {
        setImplicitSize(measured.width(), measured.height());
        emit contentSizeChanged(measured);
    }
    requestContent();
}

QRect ToolTipItem::cardRect() const {
    return QRect(QPoint(), size().toSize())
        .adjusted(shadowMargin, shadowMargin, -shadowMargin, -shadowMargin);
}

void ToolTipItem::updateShadow(qreal dpr) {
    const QSize pixelSize = size().toSize() * dpr;
    if (m_shadow.size() == pixelSize && m_shadow.devicePixelRatio() == dpr)
        return;
    QImage mask(pixelSize, QImage::Format_ARGB32_Premultiplied);
    mask.setDevicePixelRatio(dpr);
    mask.fill(Qt::transparent);
    {
        QPainter painter(&mask);
        painter.translate(0, 4);
        drawFrame(painter, cardRect(), m_background, m_border);
    }
    m_shadow = ImageUtils::blurredAlpha(std::move(mask), 24, m_shadowColor);
}

void ToolTipItem::requestContent() {
    polish();
    update();
}

void ToolTipItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged)
        requestContent();
}

void ToolTipItem::geometryChange(const QRectF &geometry, const QRectF &oldGeometry) {
    QQuickItem::geometryChange(geometry, oldGeometry);
    if (geometry.size() != oldGeometry.size())
        requestContent();
}

void ToolTipItem::updatePolish() {
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const auto pixels = size().toSize() * dpr;
    if (pixels.isEmpty()) {
        m_cardImage = {};
        return;
    }
    updateShadow(dpr);
    m_cardImage = m_shadow;
    QPainter painter(&m_cardImage);
    drawFrame(painter, cardRect(), m_background, m_border);
    const auto content = cardRect().adjusted(horizontalPadding, verticalPadding, -horizontalPadding,
                                             -verticalPadding);
    painter.setClipRect(content);
    for (const auto &block : std::as_const(m_blocks)) {
        if (!content.intersects(block.rect))
            continue;
        painter.save();
        painter.setClipRect(block.rect, Qt::IntersectClip);
        painter.setPen(block.color);
        painter.setFont(block.font);
        if (block.rich) {
            QTextDocument doc;
            prepareDocument(doc, block.text, block.font);
            doc.setTextWidth(block.rect.width());
            QAbstractTextDocumentLayout::PaintContext context;
            context.palette.setColor(QPalette::Text, block.color);
            const auto y = std::max(0.0, (block.rect.height() - doc.size().height()) / 2);
            painter.translate(block.rect.x(), block.rect.y() + std::floor(y));
            doc.documentLayout()->draw(&painter, context);
        } else {
            const auto flags = block.text.isRightToLeft()
                                   ? Qt::AlignRight | Qt::TextForceRightToLeft
                                   : Qt::AlignLeft | Qt::TextForceLeftToRight;
            painter.drawText(block.rect, flags | Qt::AlignVCenter, block.text);
        }
        painter.restore();
    }
}

QSGNode *ToolTipItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) {
    if (m_cardImage.isNull()) {
        delete oldNode;
        return nullptr;
    }
    auto *texture = window()->createTextureFromImage(m_cardImage);
    if (!texture) {
        delete oldNode;
        return nullptr;
    }
    auto *node = static_cast<QSGImageNode *>(oldNode);
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Nearest);
    }
    node->setTexture(texture);
    node->setRect(boundingRect());
    return node;
}
