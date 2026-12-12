#include "ScreenControlRaster.h"
#include "DialogFocus.h"
#include "FocusTapObserver.h"
#include "TextContextTarget.h"
#include "UI/Utils/ScreenTextImage.h"
#include "UI/Utils/QuickIconSource.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <QSysInfo>
#include <lite/GUI/Controls/LevelMeterItem.h>

#include <private/qcssutil_p.h>
#include <QApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QStyle>
#include <qqml.h>
#include <algorithm>
#include <cmath>
#include <numbers>

void registerScreenControls() {
    static const int meter =
        qmlRegisterType<LevelMeterItem>("DsEditor.Controls", 1, 0, "LevelMeterItem");
    static const int label =
        qmlRegisterType<ScreenLabelRaster>("DsEditor.Controls", 1, 0, "ScreenLabelRaster");
    static const int shape =
        qmlRegisterType<ScreenShapeRaster>("DsEditor.Controls", 1, 0, "ScreenShapeRaster");
    static const int progress =
        qmlRegisterType<ScreenProgressRaster>("DsEditor.Controls", 1, 0, "ScreenProgressRaster");
    static const int textContextTarget =
        qmlRegisterType<TextContextTarget>("DsEditor.Controls", 1, 0, "TextContextTarget");
    static const int dialogFocus = qmlRegisterUncreatableType<DialogFocus>(
        "DsEditor.Controls", 1, 0, "DialogFocus", QStringLiteral("Attached properties only"));
    Q_UNUSED(dialogFocus)
    static const int focusTapObserver =
        qmlRegisterType<FocusTapObserver>("DsEditor.Controls", 1, 0, "FocusTapObserver");
    static const int style =
        qmlRegisterSingletonType<ScreenControlStyle>("DsEditor.Controls", 1, 0, "ScreenControlStyle",
            [](QQmlEngine *, QJSEngine *) { return new ScreenControlStyle; });
    Q_UNUSED(style)
    Q_UNUSED(focusTapObserver)
    Q_UNUSED(textContextTarget)
    Q_UNUSED(progress)
    Q_UNUSED(label)
    Q_UNUSED(shape)
    Q_UNUSED(meter)
}
Q_COREAPP_STARTUP_FUNCTION(registerScreenControls)

ScreenControlStyle::ScreenControlStyle(QObject *parent) : QObject(parent) {
    QCoreApplication::instance()->installEventFilter(this);
}

QFont ScreenControlStyle::controlFont() const {
    return QGuiApplication::font();
}

QFont ScreenControlStyle::windowSymbolFont() const {
    QFont symbol(QSysInfo::productVersion() == QStringLiteral("11")
                     ? QStringLiteral("Segoe Fluent Icons")
                     : QStringLiteral("Segoe MDL2 Assets"));
    symbol.setPointSizeF(7.2);
    return symbol;
}

QString ScreenControlStyle::windowIcon(const QString &name, const QColor &tint, qreal dpr) const {
    const QSize size(14, 14);
    const auto path = QStringLiteral(":/svg/title-bar/%1_16_filled_white.svg").arg(name);
    const auto icon = IconUtils::createTintedSvgIcon(path, size, tint, tint);
    return quickIconSource(icon, size, dpr, QIcon::Normal);
}

int ScreenControlStyle::disabledTextMargin() const {
    return QApplication::style()->styleHint(QStyle::SH_EtchDisabledText) ? 1 : 0;
}

bool ScreenControlStyle::eventFilter(QObject *watched, QEvent *event) {
    if (watched == QCoreApplication::instance()) {
        if (event->type() == QEvent::ApplicationPaletteChange)
            emit disabledTextMarginChanged();
        else if (event->type() == QEvent::ApplicationFontChange)
            emit controlFontChanged();
    }
    return QObject::eventFilter(watched, event);
}

namespace {
    void alignToWindow(QPainter *painter, QQuickWindow *window, QPointF offset) {
        const qreal dpr = window ? qreal(float(window->effectiveDevicePixelRatio())) : 1;
        const auto transform = painter->deviceTransform();
        if (transform.m11() > 0 && transform.m22() > 0)
            painter->scale(dpr / transform.m11(), dpr / transform.m22());
        painter->translate(offset);
    }

    void clipToDeviceEdges(QPainter &painter, const QRectF &bounds) {
        const auto transform = painter.deviceTransform();
        const auto pixels = transform.mapRect(bounds);
        const QRectF clip(QPointF(pixels.topLeft().toPoint()),
                          QPointF(pixels.bottomRight().toPoint()));
        painter.setClipRect(transform.inverted().mapRect(clip), Qt::IntersectClip);
    }

    void drawOverTranslucentSurface(QPainter &painter, const QRectF &bounds, int flags,
                                    const QString &text, QColor surface) {
        const auto transform = painter.deviceTransform();
        const auto pixels =
            transform.mapRect(painter.boundingRect(bounds, flags, text).adjusted(-1, -1, 1, 1))
                .toAlignedRect()
                .intersected(QRect(0, 0, painter.device()->width(), painter.device()->height()));
        if (pixels.isEmpty())
            return;
        ScreenTextImage glyphs(QImage(pixels.size(), QImage::Format_RGB32));
        glyphs.fill(surface.rgb());
        QPainter textPainter(&glyphs);
        textPainter.setFont(painter.font());
        textPainter.setPen(painter.pen());
        textPainter.setTransform(transform * QTransform::fromTranslate(-pixels.x(), -pixels.y()));
        textPainter.drawText(bounds, flags, text);
        textPainter.end();

        // Retain the screen's colored glyph coverage without covering the content
        // behind the translucent notice. Only pixels touched by a glyph carry alpha.
        const auto ink = painter.pen().color();
        const int base[] = {surface.red(), surface.green(), surface.blue()};
        const int foreground[] = {ink.red(), ink.green(), ink.blue()};
        QImage mask(pixels.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < mask.height(); ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(glyphs.constScanLine(y));
            auto *output = reinterpret_cast<QRgb *>(mask.scanLine(y));
            for (int x = 0; x < mask.width(); ++x) {
                const int color[] = {qRed(line[x]), qGreen(line[x]), qBlue(line[x])};
                int alpha = 0;
                for (int k = 0; k < 3; ++k) {
                    const int change = color[k] - base[k];
                    const int full = foreground[k] - base[k];
                    if (change && full)
                        alpha = std::max(alpha, qBound(0, qRound(255.0 * change / full), 255));
                }
                const auto channel = [&](int k) {
                    return qBound(0, color[k] - qRound(base[k] * (255 - alpha) / 255.0), alpha);
                };
                output[x] = qRgba(channel(0), channel(1), channel(2), alpha);
            }
        }
        painter.drawImage(transform.inverted().mapRect(QRectF(pixels)), mask);
    }
}

ScreenLabelRaster::ScreenLabelRaster(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    connect(this, &ScreenLabelRaster::labelChanged, this, &ScreenLabelRaster::updateMetrics);
    connect(this, &ScreenLabelRaster::appearanceChanged, this, &QQuickItem::update);
}

void ScreenLabelRaster::setLabel(const QString &text, const QFont &font, const QColor &ink,
                                 Qt::Alignment horizontalAlignment) {
    if (m_text != text || m_font != font) {
        m_text = text;
        m_font = font;
        emit labelChanged();
    }
    if (m_color != ink || m_alignment != horizontalAlignment) {
        m_color = ink;
        m_alignment = horizontalAlignment;
        emit appearanceChanged();
    }
}

int ScreenLabelRaster::platformMnemonicFlags() const {
    return QApplication::style()->styleHint(QStyle::SH_UnderlineShortcut)
        ? Qt::TextShowMnemonic : Qt::TextShowMnemonic | Qt::TextHideMnemonic;
}

void ScreenLabelRaster::geometryChange(const QRectF &geometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(geometry, oldGeometry);
    if (m_wrap && geometry.width() != oldGeometry.width())
        updateMetrics();
}

void ScreenLabelRaster::updateMetrics() {
    const QFontMetrics metrics(m_font);
    const auto natural = metrics.size(int(Qt::TextSingleLine) | m_mnemonicFlags, m_text);
    const auto textWidth = qRound(width()) - 2 * glyphMargin();
    const int fittedHeight =
        m_wrap && textWidth > 0
            ? metrics.boundingRect(QRect(0, 0, textWidth, 0), Qt::TextWordWrap, m_text)
                  .height()
            : natural.height();
    setImplicitSize(natural.width(), fittedHeight);
    update();
}

void ScreenLabelRaster::paint(QPainter *painter) {
    if (m_text.isEmpty())
        return;
    alignToWindow(painter, window(), m_pixelOffset);
    painter->setFont(m_font);
    painter->setPen(m_color);
    const auto alignment =
        (m_verticalAlignment & Qt::AlignVertical_Mask) | (m_alignment & Qt::AlignHorizontal_Mask);
    const auto flags = Qt::Alignment::fromInt(
        int(alignment) | (m_wrap ? Qt::TextWordWrap : Qt::TextSingleLine) | m_mnemonicFlags);
    const auto margin = glyphMargin();
    const auto bounds = boundingRect().adjusted(margin, margin, -margin, -margin);
    const int textWidth = qRound(bounds.width());
    // drawText and elidedText can measure mnemonic markers differently across scripts.
    const QString visibleText =
        m_wrap || textWidth >= implicitWidth()
            ? m_text
            : QFontMetrics(m_font).elidedText(m_text, m_elide, textWidth, m_mnemonicFlags);
    if (m_clipGlyphs)
        clipToDeviceEdges(*painter, bounds);
    if (m_layeredBackground && m_surface.isValid()) {
        drawOverTranslucentSurface(*painter, bounds, flags, visibleText, m_surface);
    } else {
        const bool transparent = m_surface.isValid() && m_surface.alpha() < 255;
        ScreenTextImage::drawText(*painter, bounds, flags, visibleText, transparent, m_surface);
    }
}

ScreenProgressRaster::ScreenProgressRaster(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    connect(this, &ScreenProgressRaster::appearanceChanged, this, &QQuickItem::update);
}

void ScreenProgressRaster::paint(QPainter *painter) {
    alignToWindow(painter, window(), m_pixelOffset);
    painter->translate(1, 1);
    painter->setRenderHint(QPainter::Antialiasing);
    const auto extent = (size() - QSizeF(2, 2)).toSize();
    clipToDeviceEdges(*painter, QRectF(QPointF{}, extent));
    const auto padding = extent.height() / 2;
    const auto length = extent.width() - 2 * padding;
    const bool busy = m_indeterminateTime >= 0;
    if (busy && (length <= 0 || extent.height() <= 0))
        return;

    QPen pen;
    pen.setWidth(extent.height());
    pen.setCapStyle(Qt::RoundCap);
    const auto line = [&](const QColor &color, int start, int end) {
        pen.setColor(color);
        painter->setPen(pen);
        painter->drawLine(start, padding, end, padding);
    };
    const auto right = extent.width() - 1 - padding;
    line(m_track, padding, right);
    if (!busy) {
        line(m_secondary, padding, padding);
        line(m_total, padding, padding + int(length * m_progress));
        line(m_currentTask, padding, padding);
        return;
    }

    constexpr double speed = 270.0;
    constexpr double frequency = 0.2;
    constexpr double minimumLength = 30.0;
    constexpr double maximumLength = 90.0;
    const auto head = std::fmod(m_indeterminateTime * speed * length / 360.0, length);
    const auto pulse = 0.5 + 0.5 * std::sin(m_indeterminateTime * frequency * 2.0 * std::numbers::pi);
    const auto span = (minimumLength + (maximumLength - minimumLength) * pulse) * length / 360.0;
    const auto tail = head - span;
    const auto headX = int(head) + padding;
    if (tail >= 0) {
        line(m_total, int(tail) + padding, headX);
    } else {
        line(m_total, padding, headX);
        line(m_total, int(length + tail) + padding, right);
    }
}

ScreenShapeRaster::ScreenShapeRaster(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    connect(this, &ScreenShapeRaster::appearanceChanged, this, &QQuickItem::update);
}

void ScreenShapeRaster::paint(QPainter *painter) {
    alignToWindow(painter, window(), m_pixelOffset);
    // Allow fractional coverage on both sides of the logical control.
    const auto bounds = boundingRect().adjusted(1, 1, -1, -1);
    if (!m_backdrop.isNull())
        painter->drawImage(bounds.topLeft(), m_backdrop);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    if (m_circle) {
        painter->setBrush(m_fill);
        painter->drawEllipse(bounds);
        return;
    }
    // The widget's paintable region begins at the rounded device edge.
    clipToDeviceEdges(*painter, bounds);
    QPainterPath shape;
    const auto shapeBounds = bounds.adjusted(m_inset, m_inset, -m_inset, -m_inset);
    const bool outlined = m_stroke.isValid() && m_stroke.alpha() > 0;
    constexpr auto allEdges = Qt::LeftEdge | Qt::RightEdge | Qt::TopEdge | Qt::BottomEdge;
    const auto inset = outlined && m_strokeEdges == allEdges ? 0.5 : 0.0;
    const auto radius = std::max<qreal>(0, m_radius - inset);
    const auto inner = shapeBounds.adjusted(inset, inset, -inset, -inset);
    const auto right = m_rightRadius < 0 ? m_radius : m_rightRadius;
    const auto cornerRadius = [&](Qt::Edges adjacent) -> qreal {
        if (m_squareEdges & adjacent)
            return 0;
        return adjacent.testFlag(Qt::RightEdge) ? right : m_radius;
    };
    constexpr auto topLeft = Qt::TopEdge | Qt::LeftEdge;
    constexpr auto topRight = Qt::TopEdge | Qt::RightEdge;
    constexpr auto bottomLeft = Qt::BottomEdge | Qt::LeftEdge;
    constexpr auto bottomRight = Qt::BottomEdge | Qt::RightEdge;
    // Square fills occupy whole device pixels, including the last column before a button gap.
    if (!outlined && cornerRadius(topLeft) <= 0 && cornerRadius(topRight) <= 0 &&
        cornerRadius(bottomLeft) <= 0 && cornerRadius(bottomRight) <= 0) {
        painter->setRenderHint(QPainter::Antialiasing, false);
        if (m_underlay.isValid() && m_underlay.alpha())
            painter->fillRect(shapeBounds, m_underlay);
        if (m_fill.isValid() && m_fill.alpha())
            painter->fillRect(shapeBounds, m_fill);
        return;
    }
    if (right == m_radius && !m_squareEdges) {
        shape.addRoundedRect(inner, radius, radius);
    } else {
        const auto limit = qMax(0.0, qMin(inner.width(), inner.height()) / 2);
        const auto fillRadius = [&](Qt::Edges adjacent) {
            return qBound(0.0, cornerRadius(adjacent) - inset, limit);
        };
        const auto tl = fillRadius(topLeft), tr = fillRadius(topRight);
        const auto bl = fillRadius(bottomLeft), br = fillRadius(bottomRight);
        const auto arc = [&](qreal x, qreal y, qreal r, qreal start) {
            if (r > 0)
                shape.arcTo(QRectF(x, y, 2 * r, 2 * r), start, -90);
            else
                shape.lineTo(x, y);
        };
        shape.moveTo(inner.left() + tl, inner.top());
        arc(inner.right() - 2 * tr, inner.top(), tr, 90);
        arc(inner.right() - 2 * br, inner.bottom() - 2 * br, br, 0);
        arc(inner.left(), inner.bottom() - 2 * bl, bl, 270);
        arc(inner.left(), inner.top(), tl, 180);
        shape.closeSubpath();
    }
    if (m_underlay.isValid() && m_underlay.alpha())
        painter->fillPath(shape, m_underlay);
    if (m_fill.isValid() && m_fill.alpha())
        painter->fillPath(shape, m_fill);
    if (outlined) {
        constexpr auto solid = QCss::BorderStyle_Solid;
        constexpr QCss::BorderStyle styles[] = {solid, solid, solid, solid};
        const int widths[] = {
            int(m_strokeEdges.testFlag(Qt::TopEdge)), int(m_strokeEdges.testFlag(Qt::RightEdge)),
            int(m_strokeEdges.testFlag(Qt::BottomEdge)), int(m_strokeEdges.testFlag(Qt::LeftEdge))};
        const QBrush brush(m_stroke);
        QBrush brushes[] = {brush, brush, brush, brush};
        if (m_bottomStroke.isValid())
            brushes[QCss::BottomEdge] = m_bottomStroke;
        const auto cornerSize = [&](Qt::Edges adjacent) {
            const int r = qRound(cornerRadius(adjacent));
            return QSize(r, r);
        };
        const QSize radii[] = {cornerSize(topLeft), cornerSize(topRight), cornerSize(bottomLeft),
                               cornerSize(bottomRight)};
        qDrawBorder(painter, shapeBounds.toRect(), styles, widths, brushes, radii);
    }
}
