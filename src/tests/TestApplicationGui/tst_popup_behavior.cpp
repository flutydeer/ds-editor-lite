#include "tst_application_gui.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/QuickItems.h"
#include <lite/GUI/Controls/ToolTip.h>

#include <QCoreApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QShortcut>
#include <QWheelEvent>
#include <QtTest/QTest>

namespace {
    const char kPopupScene[] = R"(
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import "qrc:/ui"

Item {
    id: root
    width: 420
    height: 320
    property alias popup: popup
    property alias opener: opener
    property alias under: under
    property alias hover: hoverArea
    property int underClicks: 0
    property int popupInsideClicks: 0
    property int wheelSteps: 0
    property bool underHovered: false
    property int popupSpace: 0

    Basic.Button {
        id: opener
        objectName: "popupOpener"
        x: 8
        y: 8
        width: 110
        height: 32
        text: "Open"
        focusPolicy: Qt.NoFocus
        onClicked: popup.open()
    }

    Basic.Button {
        id: under
        objectName: "popupUnder"
        x: 8
        y: 56
        width: 110
        height: 32
        text: "Under"
        onClicked: root.underClicks += 1
    }

    Rectangle {
        id: hoverArea
        objectName: "popupWheelArea"
        x: 150
        y: 56
        width: 120
        height: 100
        color: "#223344"

        HoverHandler {
            onHoveredChanged: root.underHovered = hovered
        }
        WheelHandler {
            onWheel: function(event) {
                root.wheelSteps += event.angleDelta.y > 0 ? 1 : -1
                event.accepted = true
            }
        }
    }

    Basic.Popup {
        id: popup
        objectName: "popupUnderTest"
        popupType: Basic.Popup.Item
        x: 180
        y: 8
        width: 150
        height: 92
        focus: true
        modal: false
        closePolicy: Basic.Popup.CloseOnPressOutside | Basic.Popup.CloseOnEscape
        background: PopupSurface { popup: popup }

        contentItem: FocusScope {
            focus: true
            implicitWidth: 150
            implicitHeight: 92
            Keys.onSpacePressed: (event) => {
                root.popupSpace += 1
                event.accepted = true
            }
            Basic.Button {
                objectName: "popupInsideButton"
                anchors.fill: parent
                text: "Inside"
                onClicked: root.popupInsideClicks += 1
            }
        }
    }
}
)";

    QQuickItem *createPopupScene(QQuickWindow &window) {
        QQmlComponent component(&sharedEditorQmlEngine());
        component.setData(QByteArray(kPopupScene), QUrl(QStringLiteral("qrc:/tests/PopupBehavior.qml")));
        if (component.isError()) {
            qWarning().noquote() << component.errorString();
            return nullptr;
        }
        auto *item = qobject_cast<QQuickItem *>(component.create());
        if (!item)
            return nullptr;
        QQmlEngine::setObjectOwnership(item, QQmlEngine::CppOwnership);
        item->setParent(window.contentItem());
        item->setParentItem(window.contentItem());
        item->setSize(window.contentItem()->size());
        return item;
    }

    bool popupVisible(QQuickItem *scene) {
        auto *popup = scene->property("popup").value<QObject *>();
        return popup && popup->property("visible").toBool();
    }
}

void ApplicationGuiTests::inWindowPopupOutsidePressDismissesWithoutActivation() {
    QQuickWindow window;
    TestSupport::showQuickEditorWindow(window, {420, 320});
    QQuickItem *scene = createPopupScene(window);
    QVERIFY(scene);
    auto *opener = scene->findChild<QQuickItem *>(QStringLiteral("popupOpener"));
    auto *under = scene->findChild<QQuickItem *>(QStringLiteral("popupUnder"));
    QVERIFY(opener && under);

    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));

    // The press that dismisses a popup belongs to the popup, not to the control below it.
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(under));
    QTRY_VERIFY(!popupVisible(scene));
    QCoreApplication::processEvents();
    QCOMPARE(scene->property("underClicks").toInt(), 0);
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(under));
    QCOMPARE(scene->property("underClicks").toInt(), 1);

    // Clicking the anchor again dismisses the popup instead of reopening it.
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(!popupVisible(scene));
    QCoreApplication::processEvents();
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));
}

void ApplicationGuiTests::inWindowPopupBlocksUnderlyingPointerAndWheel() {
    QQuickWindow window;
    TestSupport::showQuickEditorWindow(window, {420, 320});
    QQuickItem *scene = createPopupScene(window);
    QVERIFY(scene);
    auto *opener = scene->findChild<QQuickItem *>(QStringLiteral("popupOpener"));
    auto *hoverArea = scene->findChild<QQuickItem *>(QStringLiteral("popupWheelArea"));
    QVERIFY(opener && hoverArea);

    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));
    const auto hoverPosition = TestSupport::quickCenter(hoverArea);
    QTest::mouseMove(&window, hoverPosition);
    QCoreApplication::processEvents();
    QVERIFY(!scene->property("underHovered").toBool());

    const auto sendWheel = [&](int delta) {
        const QPointF position(hoverPosition);
        QWheelEvent wheel(position, window.mapToGlobal(position), QPoint(), QPoint(0, delta),
                          Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QGuiApplication::sendEvent(&window, &wheel);
    };
    sendWheel(120);
    QCOMPARE(scene->property("wheelSteps").toInt(), 0);

    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible(scene));
    QCoreApplication::processEvents();
    QTest::mouseMove(&window, {80, 60});
    QTest::mouseMove(&window, hoverPosition);
    QTRY_VERIFY(scene->property("underHovered").toBool());
    sendWheel(120);
    QCOMPARE(scene->property("wheelSteps").toInt(), 1);
}

void ApplicationGuiTests::inWindowPopupBlocksWindowShortcuts() {
    QQuickWindow window;
    TestSupport::showQuickEditorWindow(window, {420, 320});
    QQuickItem *scene = createPopupScene(window);
    QVERIFY(scene);
    auto *opener = scene->findChild<QQuickItem *>(QStringLiteral("popupOpener"));
    QVERIFY(opener);

    int shortcutActivations = 0;
    QShortcut shortcut(QKeySequence(Qt::Key_Space), &window);
    shortcut.setContext(Qt::WindowShortcut);
    connect(&shortcut, &QShortcut::activated, &window, [&] { ++shortcutActivations; });

    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));
    QTest::keyClick(&window, Qt::Key_Space);
    QTRY_COMPARE(scene->property("popupSpace").toInt(), 1);
    QCOMPARE(shortcutActivations, 0);

    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible(scene));
    QTest::keyClick(&window, Qt::Key_Space);
    QTRY_COMPARE(shortcutActivations, 1);
}

void ApplicationGuiTests::inWindowPopupClosesWhenOwnerDeactivates() {
    QQuickWindow window;
    TestSupport::showQuickEditorWindow(window, {420, 320});
    QQuickItem *scene = createPopupScene(window);
    QVERIFY(scene);
    auto *opener = scene->findChild<QQuickItem *>(QStringLiteral("popupOpener"));
    QVERIFY(opener);
    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));

    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(&window, &deactivate);
    QTRY_VERIFY(!popupVisible(scene));
}

void ApplicationGuiTests::inWindowPopupDismissesAndBlocksToolTips() {
    QQuickWindow window;
    TestSupport::showQuickEditorWindow(window, {420, 320});
    QQuickItem *scene = createPopupScene(window);
    QVERIFY(scene);
    auto *opener = scene->findChild<QQuickItem *>(QStringLiteral("popupOpener"));
    QVERIFY(opener);

    ToolTip tip(QStringLiteral("Popup hint"), &window);
    tip.setAnimationEnabled(false);
    const auto position = window.mapToGlobal(QPoint(60, 260));
    tip.showAt(position, &window);
    QTRY_VERIFY(tip.isVisible());

    QTest::mouseClick(&window, Qt::LeftButton, {}, TestSupport::quickCenter(opener));
    QTRY_VERIFY(popupVisible(scene));
    QTRY_VERIFY(!tip.isVisible());
    tip.showAt(position, &window);
    QCoreApplication::processEvents();
    QVERIFY(!tip.isVisible());

    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible(scene));
    QCoreApplication::processEvents();
    tip.showAt(position, &window);
    QTRY_VERIFY(tip.isVisible());
    tip.hideImmediately();
}
