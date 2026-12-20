#include "PopupWindowStyle.h"
#include "ControlStyle.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickWindow>
#include <algorithm>

namespace {
    constexpr qreal kWindowInset = 6;

    QRectF clampBounds(const QQuickWindow *window) {
        if (!window)
            return {};
        return QRectF(0, 0, window->width(), window->height())
            .adjusted(kWindowInset, kWindowInset, -kWindowInset, -kWindowInset);
    }
}

PopupWindowStyle::PopupWindowStyle(QObject *parent) : QObject(parent) {
    connect(ThemeManager::instance(), &ThemeManager::animationSettingsChanged, this,
            &PopupWindowStyle::motionScaleChanged);
}

bool PopupWindowStyle::consumeTouchMouse(QEvent *event) {
    if (event->type() != QEvent::MouseMove && event->type() != QEvent::MouseButtonPress &&
        event->type() != QEvent::MouseButtonDblClick && event->type() != QEvent::MouseButtonRelease)
        return false;
    // Windows promotes a finger to a mouse as well. Popup grabs run before
    // Quick discards this duplicate, so a press could close its own popup.
    const auto *mouse = static_cast<QMouseEvent *>(event);
    if (mouse->deviceType() != QInputDevice::DeviceType::TouchScreen ||
        mouse->button() == Qt::RightButton)
        return false;
    event->accept();
    return true;
}

QPointF PopupWindowStyle::below(QQuickItem *anchor, QSizeF size) const {
    if (!anchor || !anchor->window() || !size.isValid())
        return {};
    auto *window = anchor->window();
    const auto bounds = clampBounds(window);
    const auto topLeft = anchor->mapToScene(QPointF());
    const auto bottom = anchor->mapToScene(QPointF(0, anchor->height()));
    const qreal below = bounds.bottom() - bottom.y();
    const qreal above = topLeft.y() - bounds.top();
    const qreal y =
        below >= size.height() || below >= above ? bottom.y() : topLeft.y() - size.height();
    const qreal x =
        topLeft.x() + (QGuiApplication::isRightToLeft() ? anchor->width() - size.width() : 0);
    const auto clampedX =
        std::clamp(x, bounds.left(), std::max(bounds.left(), bounds.right() - size.width()));
    const auto clampedY =
        std::clamp(y, bounds.top(), std::max(bounds.top(), bounds.bottom() - size.height()));
    return anchor->mapFromScene(QPointF(clampedX, clampedY));
}

ChoiceMetrics PopupWindowStyle::choiceMetrics(const QFont &font) {
    return {ControlStyle::listItemHeight(font, 0), 7};
}

QRectF PopupWindowStyle::placeChoice(QQuickItem *selector, int count, int padding,
                                     const ChoiceMetrics &metrics) const {
    if (!selector || !selector->window())
        return {};
    const auto bounds = clampBounds(selector->window());
    const auto field = selector->mapToScene(QPointF());
    const int width = std::min(qRound(selector->width()), qRound(bounds.width()));
    const int row = metrics.rowHeight;
    int height = std::min(count * row + 2 * padding, qRound(bounds.height()));
    const auto fieldHeight = qRound(selector->height());
    int top = qRound(field.y());
    const int below = std::max(0, qRound(bounds.bottom() + 1 - (field.y() + fieldHeight - 1)));
    const int above = std::max(0, qRound(field.y() + 1 - bounds.top()));
    if (height <= below || (above < height && below >= above)) {
        height = std::min(height, below);
        top += fieldHeight - 1;
    } else {
        height = std::min(height, above);
        top += 1 - height;
    }
    const int left =
        std::clamp(qRound(field.x()), qRound(bounds.left()), qRound(bounds.right()) - width + 1);
    top = std::clamp(top, qRound(bounds.top()), qRound(bounds.bottom()) - height + 1);
    const auto offset = QPointF(left, top) - field;
    return QRectF(offset, QSizeF(width, height));
}

int PopupWindowStyle::menuPadding(const QColor &) {
    return 7;
}

QColor PopupWindowStyle::popupSurface(const QColor &surface, bool) {
    auto color = surface;
    color.setAlpha(0xD9);
    return color;
}

QQuickItem *PopupWindowStyle::workspaceBackdrop(QQuickItem *item) {
    if (!item || !item->window() || !item->window()->contentItem())
        return nullptr;
    auto *backdrop =
        item->window()->contentItem()->findChild<QQuickItem *>(QStringLiteral("workspaceBackdrop"));
    return backdrop && !backdrop->isAncestorOf(item) ? backdrop : nullptr;
}

bool PopupWindowStyle::blurAvailable(QQuickItem *item) {
    if (!item || !item->window())
        return false;
    const auto *renderer = item->window()->rendererInterface();
    if (!renderer)
        return false;
    const auto api = renderer->graphicsApi();
    return api != QSGRendererInterface::Software && api != QSGRendererInterface::OpenVG;
}

qreal PopupWindowStyle::motionScale() const {
    return ThemeManager::instance()->animationScale();
}
