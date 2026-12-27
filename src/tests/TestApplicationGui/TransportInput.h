#pragma once

#include "UI/Views/Common/PopupInlineEditLabel.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "../TestSupport/QuickItems.h"
#include <QSignalSpy>
#include <QtTest/QTest>

namespace TransportInput {
    inline QQuickItem *view(const PopupInlineEditLabel *control) {
        const auto *controller = qobject_cast<PlaybackView *>(control->parent());
        return controller ? controller->quickTransportItem() : nullptr;
    }

    inline QQuickWindow *host(const PopupInlineEditLabel *control) {
        auto *item = view(control);
        return item ? item->window() : nullptr;
    }

    inline QQuickItem *readout(const PopupInlineEditLabel *control) {
        auto *owner = view(control);
        return owner ? owner->findChild<QQuickItem *>(control->objectName()) : nullptr;
    }

    inline QQuickItem *editor(const PopupInlineEditLabel *control) {
        auto *item = readout(control);
        return item ? item->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"))
                    : nullptr;
    }

    inline bool waitForHoverFrame(QQuickWindow &window) {
        // Let Quick process the previous native move before crossing the readout edge.
        QSignalSpy frame(&window, &QQuickWindow::afterAnimating);
        window.update();
        return !frame.isEmpty() || frame.wait();
    }

    inline void expand(const PopupInlineEditLabel *control) {
        auto *field = readout(control);
        QVERIFY(field && field->isVisible() && field->window());
        TestSupport::hoverPopupControl(field);
        auto *arrow = field->findChild<QQuickItem *>(QStringLiteral("transportExpand"));
        QVERIFY(arrow);
        QVERIFY(waitForHoverFrame(*field->window()));
        QTRY_VERIFY(arrow->isVisible());
        const auto point = TestSupport::quickCenter(arrow);
        QVERIFY(field->window()->contentItem()->boundingRect().contains(point));
        QVERIFY(point.y() > field->mapToScene({0, field->height()}).y());
        TestSupport::hoverPopupControl(arrow);
        QVERIFY(arrow->isVisible());
        QSignalSpy opening(control, &PopupInlineEditLabel::popupAboutToShow);
        QTest::mouseClick(field->window(), Qt::LeftButton, {}, point);
        QCOMPARE(opening.size(), 1);
        QVERIFY(!arrow->isVisible());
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
