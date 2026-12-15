#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"

#include "UI/Dialogs/Base/MessageDialog.h"

#include <QScreen>
#include <QFontMetrics>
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
    dialog.addButton(QStringLiteral("Cancel"), 0, QPlatformDialogHelper::RejectRole);
    dialog.addAccentButton(QStringLiteral("OK"), 1, QPlatformDialogHelper::AcceptRole);
    dialog.addCheckBox(QStringLiteral("Remember my choice"));
    if (dialogWidth) {
        dialog.setMinimumWidth(dialogWidth);
        dialog.setMaximumWidth(dialogWidth);
        dialog.resize(dialogWidth, dialog.height());
    }
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *label = dialog.bodyItem()->findChild<QQuickItem *>(QStringLiteral("DialogMessageLabel"));
    QVERIFY(label);
    QCOMPARE(label->property("text").toString(), message);
    QTRY_VERIFY(label->implicitHeight() > 0 && label->height() >= label->implicitHeight());
    if (dialogWidth)
        QVERIFY(label->height() > QFontMetrics(QGuiApplication::font()).height());
    const auto lastPixel = label->mapToScene(QPointF(label->width() - 1, label->height() - 1));
    const auto bottom = dialog.mapToGlobal(lastPixel.toPoint());
    QVERIFY(QRect(QPoint(), dialog.size()).contains(lastPixel.toPoint()));
    auto *choice = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                               QAccessible::CheckBox);
    QVERIFY(choice);
    QCOMPARE_LT(bottom.y(), choice->rect().top());
    QVERIFY(dialog.width() <= dialog.screen()->availableGeometry().width());
    QVERIFY(dialog.height() <= dialog.screen()->availableGeometry().height());
    if (updateWhileVisible) {
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier,
                          dialog.mapFromGlobal(choice->rect().center()));
        QVERIFY(dialog.isCheckBoxChecked());
        QTest::keyClick(&dialog, Qt::Key_Space);
        QVERIFY(!dialog.isCheckBoxChecked());

        dialog.setHeading(message);
        dialog.setMessage(message + QStringLiteral("\nPlease confirm your choice."));
        auto *title =
            dialog.bodyItem()->findChild<QQuickItem *>(QStringLiteral("DialogTitleLabel"));
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), message);
        QTRY_VERIFY(title->height() >= title->implicitHeight() &&
                    label->height() >= label->implicitHeight());
    }
}
