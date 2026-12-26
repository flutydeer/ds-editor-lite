#include "tst_application_gui.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"

#include <QFontInfo>
#include <QQmlComponent>
#include <QQuickItem>
#include <QStringListModel>

void ApplicationGuiTests::dropdownTracksOffscreenLabelsAndRevealsTheSelection() {
    QQuickWindow host;
    QStringListModel model(QStringList(100, QStringLiteral("Short")));
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls.Basic as Basic
        import "qrc:/ui" as Ui
        Flickable {
            width: 820
            height: 560
            contentHeight: 1000
            Ui.ThemedChoice {
                objectName: "field"
                x: 30
                y: 60
                width: 90
                textRole: "display"
                popupType: Basic.Popup.Item
            }
        }
    )", QUrl(QStringLiteral("qrc:/test/ChoicePage.qml")));
    std::unique_ptr<QObject> page(component.create());
    auto *scroll = qobject_cast<QQuickItem *>(page.get());
    QVERIFY2(scroll, qPrintable(component.errorString()));
    scroll->setParentItem(host.contentItem());
    auto *field = scroll->findChild<QQuickItem *>(QStringLiteral("field"));
    QVERIFY(field && field->setProperty("model", QVariant::fromValue(&model)));
    auto *popup = field->property("popup").value<QObject *>();
    QVERIFY(popup);
    auto *list = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    TestSupport::showQuickEditorWindow(host, {820, 560});
    const auto open = [&](int index) {
        QVERIFY(field->setProperty("currentIndex", index));
        QVERIFY(QMetaObject::invokeMethod(popup, "open"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QQuickItem *option = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(option), index) &&
                    option && option->isVisible() && !option->size().isEmpty());
        QTRY_VERIFY(list->contains(option->mapToItem(list, option->boundingRect().center())));
        QCOMPARE(option->property("text").toString(), model.data(model.index(index)).toString());
    };
    const auto dismiss = [&](int y) {
        QVERIFY(scroll->setProperty("contentY", y));
        QTRY_VERIFY(!popup->property("visible").toBool());
    };
    open(84);
    const auto narrow = popup->property("width").toReal();
    dismiss(10);
    QVERIFY(model.setData(model.index(2), QStringLiteral("A much longer label outside the view")));
    open(84);
    const auto wide = popup->property("width").toReal();
    QVERIFY(wide > narrow);
    dismiss(20);
    open(2);
    QCOMPARE(popup->property("width").toReal(), wide);
    dismiss(30);
    const auto original = field->property("font").value<QFont>();
    auto font = original;
    font.setPixelSize(QFontInfo(original).pixelSize() + 5);
    QVERIFY(field->setProperty("font", font));
    open(96);
    QVERIFY(popup->property("width").toReal() > wide);
    dismiss(40);
    QVERIFY(field->setProperty("font", original));
    open(96);
    QCOMPARE(popup->property("width").toReal(), wide);
    dismiss(30);
    model.setStringList(QStringList(100, QStringLiteral("Short")));
    open(96);
    QCOMPARE(popup->property("width").toReal(), narrow);
    dismiss(40);
}
