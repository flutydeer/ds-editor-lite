#include "PopupWindowStyle.h"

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

QVariantMap PopupWindowStyle::choiceMetrics(const QFont &font, const QString &text) const {
    QStyleOptionViewItem row;
    row.state = QStyle::State_Enabled;
    row.features = QStyleOptionViewItem::HasDisplay;
    row.font = font;
    row.fontMetrics = QFontMetrics(font);
    row.text = text.isEmpty() ? QStringLiteral("M") : text;
    const auto *style = QApplication::style();
    QStyleOptionComboBox combo;
    return {{"rowHeight", 8 + style->sizeFromContents(QStyle::CT_ItemViewItem, &row, {}).height()},
            {"labelInset", 5 + style->pixelMetric(QStyle::PM_FocusFrameHMargin, &row)},
            {"menuStyle", bool(style->styleHint(QStyle::SH_ComboBox_Popup, &combo))}};
}

int PopupWindowStyle::menuRowHeight(const QFont &font) const {
    return qMax(16, QFontMetrics(font).height()) + 10;
}
