#include "PopupWindowStyle.h"
#include <QPainter>

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/SystemUtils.h>
#include <QApplication>
#include <QPlatformSurfaceEvent>
#include <QScreen>
#include <QStyle>
#include <QStyleOption>
#include <qqml.h>
#include <algorithm>

static void registerPopupWindowStyle() {
    qmlRegisterSingletonType<PopupWindowStyle>("DsEditor.Controls", 1, 0, "PopupWindowStyle",
        [](QQmlEngine *, QJSEngine *) { return new PopupWindowStyle; });
}
Q_COREAPP_STARTUP_FUNCTION(registerPopupWindowStyle)

bool PopupWindowStyle::configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                       QVariant initialPosition) {
    if (!window || !owner || window == owner || window->type() != Qt::Popup)
        return false;
    // Quick shows a Popup.Window before its positioner runs. Give the first native frame its anchor.
    if (!window->isVisible() && initialPosition.canConvert<QPointF>() &&
        !QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        const auto point = initialPosition.toPointF();
        window->setPosition(int(point.x()), int(point.y()));
    }
    if (surface.alpha() != 255 || QGuiApplication::platformName() != QStringLiteral("windows") ||
        !SystemUtils::isWindows11())
        return false;

    window->setColor(surface);
    if (!window->handle()) {
        auto format = window->format();
        format.setAlphaBufferSize(0);
        window->setFormat(format);
    } else {
        WindowFrameUtils::applyPopupEffects(*window);
    }
    window->installEventFilter(this);
    return true;
}

bool PopupWindowStyle::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceCreated)
        WindowFrameUtils::applyPopupEffects(*static_cast<QWindow *>(object));
    return false;
}

QPointF PopupWindowStyle::below(QQuickItem *anchor, QSizeF size) const {
    if (!anchor || !anchor->window())
        return {};
    const auto top = anchor->mapToGlobal(QPointF());
    const auto bottom = anchor->mapToGlobal(QPointF(0, anchor->height()));
    const auto center = anchor->mapToGlobal(anchor->boundingRect().center());
    const auto *screen = QGuiApplication::screenAt(center.toPoint());
    if (!screen)
        screen = anchor->window()->screen();
    if (!screen || !size.isValid())
        return {0, anchor->height()};
    const auto bounds = QRectF(screen->availableGeometry());
    const qreal below = bounds.bottom() - bottom.y();
    const qreal above = top.y() - bounds.top();
    const qreal y = below >= size.height() || below >= above ? bottom.y() : top.y() - size.height();
    const qreal x = top.x() + (QGuiApplication::isRightToLeft() ? anchor->width() - size.width() : 0);
    const qreal right = qMax(bounds.left(), bounds.right() - size.width());
    const qreal bottomLimit = qMax(bounds.top(), bounds.bottom() - size.height());
    return anchor->mapFromGlobal(QPointF(std::clamp(x, bounds.left(), right),
                                         std::clamp(y, bounds.top(), bottomLimit)));
}

ChoiceMetrics PopupWindowStyle::choiceMetrics(const QFont &font, const QString &text) {
    QStyleOptionViewItem row;
    row.state = QStyle::State_Enabled;
    row.direction = QGuiApplication::layoutDirection();
    row.palette = QGuiApplication::palette();
    row.features = QStyleOptionViewItem::HasDisplay;
    row.font = font;
    row.fontMetrics = QFontMetrics(font);
    row.text = text.isEmpty() ? QStringLiteral("M") : text;
    const auto *style = QApplication::style();
    QStyleOptionComboBox combo;
    combo.state = row.state;
    combo.direction = row.direction;
    combo.palette = row.palette;
    return {8 + style->sizeFromContents(QStyle::CT_ItemViewItem, &row, {}).height(),
            5 + style->pixelMetric(QStyle::PM_FocusFrameHMargin, &row),
            bool(style->styleHint(QStyle::SH_ComboBox_Popup, &combo))};
}

ChoicePlacement PopupWindowStyle::placeChoice(QQuickItem *selector, int count, int currentIndex,
                                              int padding, const ChoiceMetrics &metrics) const {
    if (!selector)
        return {};
    const auto field = selector->mapToGlobal(QPointF()).toPoint();
    const auto center = selector->mapToGlobal(selector->boundingRect().center()).toPoint();
    const auto *display = QGuiApplication::screenAt(center);
    if (!display) {
        display = selector->window() ? selector->window()->screen() : QGuiApplication::primaryScreen();
    }
    if (!display || display->availableGeometry().isEmpty())
        return {};
    const auto screen = display->availableGeometry();
    const int width = std::min(qRound(selector->width()), screen.width());
    const int row = metrics.rowHeight;
    int height = std::min(count * row + 2 * padding, screen.height());
    const auto fieldHeight = qRound(selector->height());
    int top = field.y();
    if (metrics.menuStyle) {
        top -= currentIndex * row;
    } else {
        const int below = std::max(0, screen.bottom() + 1 - (field.y() + fieldHeight - 1));
        const int above = std::max(0, field.y() + 1 - screen.top());
        if (height <= below || (above < height && below >= above)) {
            height = std::min(height, below);
            top += fieldHeight - 1;
        } else {
            height = std::min(height, above);
            top += 1 - height;
        }
    }
    const int left = std::clamp(field.x(), screen.left(), screen.right() - width + 1);
    top = std::clamp(top, screen.top(), screen.bottom() - height + 1);
    const auto offset = QPointF(left, top) - selector->mapToGlobal(QPointF());
    QImage backdrop;
    if (metrics.menuStyle && width && height) {
        const auto dpr = qreal(float(display->devicePixelRatio()));
        backdrop = QImage(QSize(width, height) * dpr, QImage::Format_ARGB32_Premultiplied);
        backdrop.setDevicePixelRatio(dpr);
        backdrop.fill(Qt::transparent);
        QStyleOption option;
        option.state = QStyle::State_Enabled;
        option.direction = QGuiApplication::layoutDirection();
        option.palette = QGuiApplication::palette();
        option.rect = QRect(0, 0, width, height);
        QPainter painter(&backdrop);
        QApplication::style()->drawPrimitive(QStyle::PE_PanelMenu, &option, &painter);
    }
    return {QRectF(offset, QSizeF(width, height)), backdrop};
}

int PopupWindowStyle::menuRowHeight(const QFont &font) const {
    return qMax(16, QFontMetrics(font).height()) + 10;
}
