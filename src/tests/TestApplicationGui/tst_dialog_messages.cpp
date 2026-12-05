#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"

#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/DialogHeader.h"

#include <QScreen>
#include <QQuickItem>
#include <QtTest/QTest>

void ApplicationGuiTests::dialogMessagesWrap_data() {
    QTest::addColumn<QString>("message");
    QTest::addColumn<int>("dialogWidth");
    QTest::addColumn<bool>("updateWhileVisible");
    const auto cacheMessage =
        QStringLiteral("This will delete 123 cache file(s) not used by the current project. "
                       "Files used by undo history and current playback will be kept.");
    QTest::newRow("short") << QStringLiteral("Continue?") << 0 << false;
    QTest::newRow("cache-confirmation") << cacheMessage << 0 << false;
    QTest::newRow("narrow-cache-confirmation") << cacheMessage << 320 << true;
    QTest::newRow("multiline") << QStringLiteral("First line.\n\n") + cacheMessage << 360 << false;
    QTest::newRow("translated")
        << QString::fromUtf8(
               "这将删除当前工程未使用的 123 个缓存文件。撤销历史和当前播放使用的文件将会保留。")
        << 320 << false;
}

void ApplicationGuiTests::dialogMessagesWrap() {
    QFETCH(QString, message);
    QFETCH(int, dialogWidth);
    QFETCH(bool, updateWhileVisible);
    MessageDialog dialog(QStringLiteral("Clear cache"), message);
    dialog.addButton(QStringLiteral("Cancel"), 0, QDialogButtonBox::RejectRole);
    dialog.addAccentButton(QStringLiteral("OK"), 1, QDialogButtonBox::AcceptRole);
    dialog.addCheckBox(QStringLiteral("Remember my choice"));
    if (dialogWidth)
        dialog.setFixedWidth(dialogWidth);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *header = dialog.findChild<DialogHeader *>();
    QVERIFY(header && header->rootObject());
    auto *label = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("DialogMessageLabel"));
    QVERIFY(label);
    QCOMPARE(label->property("text").toString(), message);
    QTRY_VERIFY(label->implicitHeight() > 0 && label->height() >= label->implicitHeight());
    if (dialogWidth)
        QVERIFY(label->height() > dialog.fontMetrics().height());
    const auto lastPixel = label->mapToScene(QPointF(label->width() - 1, label->height() - 1));
    const auto bottom = header->mapToGlobal(lastPixel.toPoint());
    QVERIFY(dialog.rect().contains(dialog.mapFromGlobal(bottom)));
    auto *choice = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                               QAccessible::CheckBox);
    QVERIFY(choice);
    QCOMPARE_LT(bottom.y(), choice->rect().top());
    QVERIFY(dialog.width() <= dialog.screen()->availableGeometry().width());
    QVERIFY(dialog.height() <= dialog.screen()->availableGeometry().height());
    if (updateWhileVisible) {
        QTest::mouseClick(dialog.windowHandle(), Qt::LeftButton, Qt::NoModifier,
                          dialog.mapFromGlobal(choice->rect().center()));
        QVERIFY(dialog.isCheckBoxChecked());
        QTest::keyClick(dialog.windowHandle(), Qt::Key_Space);
        QVERIFY(!dialog.isCheckBoxChecked());

        dialog.setTitle(message);
        dialog.setMessage(message + QStringLiteral("\nPlease confirm your choice."));
        dialog.adjustSize();
        auto *title =
            header->rootObject()->findChild<QQuickItem *>(QStringLiteral("DialogTitleLabel"));
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), message);
        QTRY_VERIFY(title->height() >= title->implicitHeight() &&
                    label->height() >= label->implicitHeight());
    }
}
