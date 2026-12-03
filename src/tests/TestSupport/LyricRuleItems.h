#pragma once

#include "QuickItems.h"

#include <QQuickWidget>

namespace TestSupport {
    inline QQuickItem *lyricRuleControl(QQuickItem *root, const QString &name) {
        return findQuickItem(root, [&name](auto *item) { return item->objectName() == name; });
    }

    inline QQuickItem *lyricRuleControl(QQuickWidget *view, const QString &name) {
        return view ? lyricRuleControl(view->rootObject(), name) : nullptr;
    }

    inline QQuickItem *lyricRuleRow(QQuickItem *list, int index) {
        QQuickItem *row = nullptr;
        if (list)
            QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), index);
        return row;
    }
}
