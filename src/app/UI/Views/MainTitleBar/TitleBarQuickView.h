#pragma once

#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>

namespace TitleBarQuickView {
    inline QWindow *visualWindow(const QQuickItem &item) {
        if (auto *scene = item.window()) {
            if (auto *renderWindow = QQuickRenderControl::renderWindowFor(scene))
                return renderWindow;
            return scene;
        }
        return nullptr;
    }

    inline void addWidgetBackground(QQuickWidget &view, QQuickItem &item) {
        addEmbeddedQuickWidgetBackground(view, item, [&item](QPointF origin) {
            item.setProperty("windowOrigin", origin);
        });
    }
}
