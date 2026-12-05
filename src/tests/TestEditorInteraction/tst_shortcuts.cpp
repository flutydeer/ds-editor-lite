#include "tst_editor_interaction.h"
#include "../TestSupport/QuickEditorWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/Common/EditorShortcutUtils.h"

#include <QDebug>
#include <QQmlComponent>
#include <QShortcut>
#include <QSignalSpy>
#include <QtTest/QTest>

namespace {
    QQuickItem *mount(QQuickWindow &window, const QByteArray &source) {
        QQmlComponent component(&sharedEditorQmlEngine());
        component.setData(source, QUrl());
        auto *object = component.create();
        auto *item = qobject_cast<QQuickItem *>(object);
        if (!item) {
            qWarning().noquote() << component.errorString();
            delete object;
            return nullptr;
        }
        item->setParent(window.contentItem());
        item->setParentItem(window.contentItem());
        return item;
    }
}

void EditorInteractionTests::editingFocusProtectsTextInput() {
    QQuickWindow editor;
    auto *canvas = new QQuickItem(editor.contentItem());
    auto *input = mount(editor, R"qml(
        import QtQuick.Controls.Basic
        TextField {
            width: 140
            text: "ab"
        }
    )qml");
    QVERIFY(input);
    int deletes = 0;
    int playRequests = 0;
    EditorShortcutUtils::addWindow(&editor, QKeySequence::Delete, &editor, [&] { ++deletes; });
    EditorShortcutUtils::addWindow(&editor, QKeySequence(Qt::Key_Space), &editor,
                                   [&] { ++playRequests; });
    TestSupport::showQuickEditorWindow(editor, {320, 120});
    if (QTest::currentTestFailed())
        return;

    canvas->forceActiveFocus();
    QVERIFY(canvas->hasActiveFocus());
    QTest::keyClick(&editor, Qt::Key_Delete);
    QCOMPARE(deletes, 1);
    input->forceActiveFocus();
    QVERIFY(input->hasActiveFocus());
    QVERIFY(input->setProperty("cursorPosition", 0));
    QCOMPARE(input->property("cursorPosition").toInt(), 0);
    QTest::keyClick(&editor, Qt::Key_Delete);
    QCOMPARE(input->property("text").toString(), QStringLiteral("b"));
    QCOMPARE(deletes, 1);
    QTest::keyClick(&editor, Qt::Key_Space);
    QCOMPARE(input->property("text").toString(), QStringLiteral(" b"));
    QCOMPARE(playRequests, 0);

    canvas->forceActiveFocus();
    QTest::keyClick(&editor, Qt::Key_Space);
    QCOMPARE(playRequests, 1);
}

void EditorInteractionTests::editorShortcutOverridesFocusedTool() {
    QQuickWindow editor;
    auto *tool = mount(editor, R"qml(
        import QtQuick
        import QtQuick.Controls.Basic
        Button {
            text: "Tool"
            checkable: true
            Keys.onShortcutOverride: event => {
                if (event.key === Qt.Key_Space)
                    event.accepted = true
            }
        }
    )qml");
    QVERIFY(tool);
    int playRequests = 0;
    auto *play = EditorShortcutUtils::addWindow(&editor, QKeySequence(Qt::Key_Space), &editor,
                                                [&] { ++playRequests; });
    TestSupport::showQuickEditorWindow(editor, {320, 120});
    if (QTest::currentTestFailed())
        return;

    tool->forceActiveFocus();
    QVERIFY(tool->hasActiveFocus());
    QTest::keyClick(&editor, Qt::Key_Space);
    QCOMPARE(playRequests, 1);
    QVERIFY(!tool->property("checked").toBool());

    play->setEnabled(false);
    QTest::keyClick(&editor, Qt::Key_Space);
    QVERIFY(tool->property("checked").toBool());
    QCOMPARE(playRequests, 1);
}

void EditorInteractionTests::editorShortcutPreservesOtherWindows() {
    QQuickWindow editor;
    int playRequests = 0;
    const QKeySequence space(Qt::Key_Space);
    EditorShortcutUtils::addWindow(&editor, space, &editor, [&] { ++playRequests; });
    TestSupport::showQuickEditorWindow(editor, {320, 120});
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&editor, Qt::Key_Space);
    QCOMPARE(playRequests, 1);

    auto *presentation = mount(editor, R"qml(
        import QtQuick
        import QtQuick.Controls.Basic
        Item {
            anchors.fill: parent
            Popup {
                objectName: "toolPopup"
                popupType: Popup.Window
                width: 140
                height: 48
                focus: true
                contentItem: Button { text: "Popup tool"; checkable: true }
            }
        }
    )qml");
    QVERIFY(presentation);
    auto *popup = presentation->findChild<QObject *>("toolPopup");
    QVERIFY(popup);
    auto *popupButton = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(popupButton);
    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    QQuickWindow *popupWindow = nullptr;
    QTRY_VERIFY(popup->property("opened").toBool() && (popupWindow = popupButton->window()) &&
                popupWindow->isExposed() && !popupWindow->size().isEmpty());
    QCOMPARE(popupWindow->type(), Qt::Popup);
    popupButton->forceActiveFocus(Qt::PopupFocusReason);
    QTRY_VERIFY(popupButton->hasActiveFocus());
    QTest::keyClick(popupWindow, Qt::Key_Space);
    QVERIFY(popupButton->property("checked").toBool());
    QCOMPARE(playRequests, 1);
    QVERIFY(QMetaObject::invokeMethod(popup, "close"));
    QTRY_VERIFY(!popup->property("visible").toBool());

    QQuickWindow other;
    auto *control = mount(other, R"qml(
        import QtQuick.Controls.Basic
        Button { text: "Other tool"; checkable: true }
    )qml");
    QVERIFY(control);
    TestSupport::showQuickEditorWindow(other, {240, 100});
    if (QTest::currentTestFailed())
        return;
    control->forceActiveFocus();
    QVERIFY(control->hasActiveFocus());
    QTest::keyClick(&other, Qt::Key_Space);
    QVERIFY(control->property("checked").toBool());
    QCOMPARE(playRequests, 1);

    QShortcut local(space, &other);
    QSignalSpy requests(&local, &QShortcut::activated);
    QTest::keyClick(&other, Qt::Key_Space);
    QCOMPARE(requests.size(), 1);
    QVERIFY(control->property("checked").toBool());
    QCOMPARE(playRequests, 1);
}
