#pragma once

#include "UI/Views/Common/PopupInlineEditLabel.h"
#include "../TestSupport/QuickItems.h"
#include <QQuickWidget>
#include <QtTest/QTest>

namespace TransportInput {
    inline QQuickWidget *view(const PopupInlineEditLabel *control) {
        return control->parent()->findChild<QQuickWidget *>(QStringLiteral("playbackButtons"));
    }

    inline QQuickWindow *host(const PopupInlineEditLabel *control) {
        return TestSupport::quickInputWindow(view(control));
    }

    inline QQuickItem *readout(const PopupInlineEditLabel *control) {
        auto *owner = view(control);
        return owner && owner->rootObject()
                   ? owner->rootObject()->findChild<QQuickItem *>(control->objectName())
                   : nullptr;
    }

    inline QQuickItem *editor(const PopupInlineEditLabel *control) {
        auto *item = readout(control);
        return item ? item->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"))
                    : nullptr;
    }

    inline void click(const PopupInlineEditLabel *control, Qt::MouseButton button,
                      bool doubleClick = false) {
        auto *item = readout(control);
        auto *input = host(control);
        QVERIFY(item && item->isVisible() && input);
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        if (doubleClick)
            QTest::mouseDClick(input, button, {}, point);
        else
            QTest::mouseClick(input, button, {}, point);
    }
}
