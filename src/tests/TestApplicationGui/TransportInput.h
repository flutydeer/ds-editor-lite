#pragma once

#include "UI/Views/Common/PopupInlineEditLabel.h"
#include <QQuickWidget>
#include <QtTest/QTest>

namespace TransportInput {
    inline QQuickWidget *host(const PopupInlineEditLabel *control) {
        return control->parent()->findChild<QQuickWidget *>(QStringLiteral("playbackButtons"));
    }

    inline QQuickItem *readout(const PopupInlineEditLabel *control) {
        auto *view = host(control);
        return view && view->rootObject()
                   ? view->rootObject()->findChild<QQuickItem *>(control->objectName())
                   : nullptr;
    }

    inline QQuickItem *editor(const PopupInlineEditLabel *control) {
        auto *item = readout(control);
        return item ? item->findChild<QQuickItem *>(control->objectName() + QStringLiteral("Input"))
                    : nullptr;
    }

    inline void click(const PopupInlineEditLabel *control, Qt::MouseButton button,
                      bool doubleClick = false) {
        auto *item = readout(control);
        QVERIFY(item && item->isVisible());
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        if (doubleClick)
            QTest::mouseDClick(host(control), button, {}, point);
        else
            QTest::mouseClick(host(control), button, {}, point);
    }
}
