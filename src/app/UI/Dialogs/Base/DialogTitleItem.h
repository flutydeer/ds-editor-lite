#pragma once

#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QQuickItem>

namespace DialogTitleItem {
    inline void addWidgetBackground(QQuickWidget &view, QQuickItem &item) {
        addEmbeddedQuickWidgetBackground(view, item, [&item](QPointF origin) {
            item.setProperty("windowOrigin", origin);
        });
    }
}
