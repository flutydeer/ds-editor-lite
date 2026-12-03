#include "ScreenToolTipMetrics.h"

#include <QApplication>
#include <QFontMetrics>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScreen>
#include <QStyle>
#include <QStyleOption>
#include <QToolTip>
#include <QWidget>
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

int ScreenToolTipMetrics::wakeDelay() const {
    return QApplication::style()->styleHint(QStyle::SH_ToolTip_WakeUpDelay);
}

QVariantMap ScreenToolTipMetrics::labelStyle() const {
    const auto font = QToolTip::font();
    const QFontMetrics metrics(font);
    const auto *style = QApplication::style();
    // Tooltips inherit the themed 1px border and 4px horizontal padding from
    // their parent. Windows creates an unparented tooltip before applying the theme.
#ifdef Q_OS_WIN
    const int frame = style->pixelMetric(QStyle::PM_ToolTipLabelFrameWidth);
#else
    constexpr int frame = 5;
#endif
    const int margin = 1 + frame;
    const bool vista = style->name() == QLatin1String("windowsvista");
    const int extraHeight = metrics.descent() == 2 && metrics.ascent() >= 11 ? 1 : 0;
    return {
        {QStringLiteral("font"),   font                            },
        {QStringLiteral("left"),   5 + margin + 1 + (vista ? 3 : 0)},
        {QStringLiteral("right"),  5 + margin + 1 + (vista ? 4 : 0)},
        {QStringLiteral("top"),    3 + margin                      },
        {QStringLiteral("bottom"), 3 + margin + extraHeight        },
    };
}

void ScreenToolTipMetrics::updateWindowMask(QQuickItem *owner, QQuickItem *content) const {
    auto *window = content ? content->window() : nullptr;
    if (!owner || !owner->window() || !window || window == owner->window())
        return;
    auto *host = QQuickRenderControl::renderWindowFor(owner->window());
    const auto *widget = host ? QWidget::find(host->winId()) : nullptr;
    const auto *style = widget ? widget->style() : QApplication::style();
    QStyleOptionFrame option;
    if (widget)
        option.initFrom(widget);
    option.rect = QRect(QPoint(), window->size());
    QStyleHintReturnMask mask;
    const bool shaped = style->styleHint(QStyle::SH_ToolTip_Mask, &option, widget, &mask);
    const auto region = shaped ? mask.region : QRegion();
    if (window->mask() != region)
        window->setMask(region);
}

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
