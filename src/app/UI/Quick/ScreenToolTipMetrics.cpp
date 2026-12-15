#include "ScreenToolTipMetrics.h"

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <private/qhighdpiscaling_p.h>
#include <qpa/qplatformcursor.h>
#include <qpa/qplatformscreen.h>
#include <qqml.h>

static void registerToolTipMetrics() {
    qmlRegisterSingletonType<ScreenToolTipMetrics>(
        "DsEditor.Controls", 1, 0, "ScreenToolTipMetrics",
        [](QQmlEngine *, QJSEngine *) { return new ScreenToolTipMetrics; });
}
Q_COREAPP_STARTUP_FUNCTION(registerToolTipMetrics)

QPointF ScreenToolTipMetrics::position(QQuickItem *owner, QPointF pointer, qreal height) const {
    if (!owner)
        return {};
    const auto global = owner->mapToGlobal(pointer).toPoint();
    const auto *screen = QGuiApplication::screenAt(global);
    const auto *platform = screen ? screen->handle() : nullptr;
    const auto *cursor = platform ? platform->cursor() : nullptr;
    const auto size = cursor ? QHighDpi::fromNativePixels(cursor->size(), platform) : QSize(16, 16);
    const auto offset =
        size.height() > 2 * height ? QPoint(size.width() / 2, 0) : QPoint(2, size.height());
    return owner->mapFromGlobal(global + offset);
}
