#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"

#include "Bootstrap/StartupDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QQuickItem>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QtTest/QTest>

namespace {
    QRect buttonRect(QWindow &window, const QString &name) {
        auto *root = QAccessible::queryAccessibleInterface(&window);
        const auto *button = TestSupport::visibleControl(root, QAccessible::Button, name);
        return button ? button->rect() : QRect{};
    }
}

void ApplicationGuiTests::dialogButtonRolesFollowPlatformLayout_data() {
    QTest::addColumn<int>("policy");
    QTest::addColumn<bool>("acceptOnRight");
    QTest::newRow("windows") << int(DialogCommand::WinLayout) << false;
    QTest::newRow("macos") << int(DialogCommand::MacLayout) << true;
    QTest::newRow("gnome") << int(DialogCommand::GnomeLayout) << true;
}

void ApplicationGuiTests::dialogButtonRolesFollowPlatformLayout() {
    QFETCH(int, policy);
    QFETCH(bool, acceptOnRight);
    const auto previousTheme = ThemeManager::instance()->currentThemeId();
    const auto previousVariant = ThemeManager::instance()->currentVariantId();
    const auto restoreTheme = qScopeGuard([&] {
        if (!previousTheme.isEmpty() && !previousVariant.isEmpty())
            ThemeManager::instance()->applyTheme(previousTheme, previousVariant);
    });
    const QuickFormDialog::Command ok{1, QStringLiteral("OK"), DialogCommand::AcceptRole, true};
    const QuickFormDialog::Command cancel{2, QStringLiteral("Cancel"), DialogCommand::RejectRole};
    const QuickFormDialog::Command discard{3, QStringLiteral("Don't save"),
                                           DialogCommand::DestructiveRole};
    QuickFormDialog dialog;
    dialog.setCommands({ok, discard, cancel});
    dialog.resize(440, 160);
    QSignalSpy chosen(&dialog, &QuickFormDialog::commandTriggered);
    dialog.show();
    auto *bar = dialog.bodyItem()->findChild<QQuickItem *>(QStringLiteral("DialogButtonBox"));
    QVERIFY(bar);
#ifdef Q_OS_MAC
    constexpr auto nativeLayout = DialogCommand::MacLayout;
#elif defined(Q_OS_LINUX)
    constexpr auto nativeLayout = DialogCommand::GnomeLayout;
#else
    constexpr auto nativeLayout = DialogCommand::WinLayout;
#endif
    QCOMPARE(bar->property("layoutPolicy").toInt(), int(nativeLayout));
    if (policy != nativeLayout)
        QVERIFY(bar->setProperty("layoutPolicy", policy));
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const auto commandsAreOrdered = [&] {
        const auto acceptRect = buttonRect(dialog, ok.text);
        const auto cancelRect = buttonRect(dialog, cancel.text);
        const auto discardRect = buttonRect(dialog, discard.text);
        if (acceptRect.isEmpty() || cancelRect.isEmpty() || discardRect.isEmpty())
            return false;
        return discardRect.right() < cancelRect.left() &&
               (acceptRect.center().x() > cancelRect.center().x()) == acceptOnRight &&
               (acceptRect.center().x() > discardRect.center().x()) == acceptOnRight;
    };
    QTRY_VERIFY(commandsAreOrdered());
    for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
        QVERIFY(ThemeManager::instance()->applyTheme(QStringLiteral("lite"), variant));
        QTRY_VERIFY(commandsAreOrdered());
        QTest::keyClick(&dialog, Qt::Key_Return);
        QCOMPARE(chosen.size(), 1);
        QCOMPARE(chosen.takeFirst().first().toInt(), ok.id);
    }
    const QuickFormDialog::Command openFolder{4, QStringLiteral("Open Folder"),
                                              DialogCommand::ActionRole, true};
    dialog.setCommands({openFolder, cancel});
    QTRY_VERIFY(!buttonRect(dialog, openFolder.text).isEmpty() &&
                buttonRect(dialog, openFolder.text).right() < buttonRect(dialog, cancel.text).left());
    if (policy == DialogCommand::MacLayout) {
        const auto midpoint = dialog.mapToGlobal(QPoint(dialog.width() / 2, 0)).x();
        QTRY_VERIFY(buttonRect(dialog, openFolder.text).right() < midpoint &&
                    buttonRect(dialog, cancel.text).left() > midpoint);
    }
    QTest::keyClick(&dialog, Qt::Key_Return);
    QCOMPARE(chosen.size(), 1);
    QCOMPARE(chosen.takeFirst().first().toInt(), openFolder.id);
}

void ApplicationGuiTests::dialogButtonResetPreservesOwnershipAndCallbacks() {
    const QuickFormDialog::Command save{1, QStringLiteral("&Save"), DialogCommand::AcceptRole,
                                        true};
    const QuickFormDialog::Command discard{2, QStringLiteral("Don't save"),
                                           DialogCommand::DestructiveRole};
    const QuickFormDialog::Command cancel{3, QStringLiteral("Cancel"), DialogCommand::RejectRole};
    QuickFormDialog dialog;
    dialog.setCommands({save, discard, cancel});
    dialog.resize(440, 160);
    QSignalSpy chosen(&dialog, &QuickFormDialog::commandTriggered);
    dialog.show();
    dialog.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QTRY_VERIFY(dialog.isActive());

    // Use the surviving commands, then restore the removed action.
    dialog.setCommands({save, cancel});
    QTRY_VERIFY(buttonRect(dialog, discard.text).isEmpty());
    QTest::keyClick(&dialog, Qt::Key_Return);
    QCOMPARE(chosen.size(), 1);
    QCOMPARE(chosen.takeFirst().first().toInt(), save.id);
    QVERIFY(TestSupport::clickDialogButton(dialog, QStringLiteral("Save")));
    QCOMPARE(chosen.size(), 1);
    QCOMPARE(chosen.takeFirst().first().toInt(), save.id);
    if (const auto mnemonic = QKeySequence::mnemonic(save.text); !mnemonic.isEmpty()) {
        QTest::keySequence(&dialog, mnemonic);
        QTRY_COMPARE(chosen.size(), 1);
        QCOMPARE(chosen.takeFirst().first().toInt(), save.id);
    }
    dialog.setCommands({save, discard, cancel});
    QVERIFY(TestSupport::clickDialogButton(dialog, discard.text));
    QCOMPARE(chosen.size(), 1);
    QCOMPARE(chosen.takeFirst().first().toInt(), discard.id);
    QVERIFY(dialog.isVisible());
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QVERIFY(!dialog.isVisible());
}

void ApplicationGuiTests::messageDialogRolesPreserveResultAndDefault_data() {
    dialogButtonRolesFollowPlatformLayout_data();
}

void ApplicationGuiTests::messageDialogRolesPreserveResultAndDefault() {
    QFETCH(int, policy);
    QFETCH(bool, acceptOnRight);
    MessageDialog dialog(QStringLiteral("Confirm"), QStringLiteral("Message"));
    dialog.addButton(QStringLiteral("Cancel"), 42, DialogCommand::RejectRole);
    dialog.addAccentButton(QStringLiteral("Proceed"), 7, DialogCommand::AcceptRole);
    const auto discardText = QStringLiteral("Discard all unsaved changes");
    dialog.addButton(discardText, 9, DialogCommand::DestructiveRole);
    auto *box = dialog.bodyItem()->findChild<QQuickItem *>(QStringLiteral("DialogButtonBox"));
    QVERIFY(box && box->setProperty("layoutPolicy", policy));
    {
        TestSupport::ModalDialogResponse<MessageDialog> answer([&](MessageDialog &prompt) {
            const auto dismiss = qScopeGuard([&] {
                if (prompt.isVisible())
                    prompt.reject();
            });
            QVERIFY(QTest::qWaitForWindowExposed(&prompt));
            auto *root = QAccessible::queryAccessibleInterface(&prompt);
            auto *cancel = TestSupport::visibleControl(root, QAccessible::Button, QStringLiteral("Cancel"));
            auto *proceed = TestSupport::visibleControl(root, QAccessible::Button, QStringLiteral("Proceed"));
            auto *discard = TestSupport::visibleControl(root, QAccessible::Button, discardText);
            QVERIFY(cancel && proceed && discard);
            QTRY_COMPARE(proceed->rect().center().x() > cancel->rect().center().x(), acceptOnRight);
            for (const auto *button : {cancel, proceed, discard})
                QVERIFY(prompt.geometry().contains(button->rect()));
            const int gap = cancel->rect().left() - discard->rect().right() - 1;
            QCOMPARE(gap, policy == DialogCommand::MacLayout ? 40 : 12);
            const QPoint between(discard->rect().right() + gap / 2, cancel->rect().center().y());
            QTest::mouseClick(&prompt, Qt::LeftButton, Qt::NoModifier, prompt.mapFromGlobal(between));
            QVERIFY(prompt.isVisible());
            QVERIFY(TestSupport::clickDialogButton(prompt, QStringLiteral("Proceed")));
        });
        QCOMPARE(dialog.exec(), 7);
    }
    QSignalSpy chosen(&dialog, &MessageDialog::buttonChosen);
    const auto chooseWithKey = [&](Qt::Key key, int expected) {
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::keyClick(&dialog, key);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.takeFirst().first().toInt(), expected);
        QVERIFY(!dialog.isVisible());
    };
    chooseWithKey(Qt::Key_Escape, -1);
    chooseWithKey(Qt::Key_Return, 42);
    if (policy == DialogCommand::WinLayout) {
        for (const bool notice : {false, true}) {
            const auto kind = notice ? StartupDialog::Kind::Information
                                     : StartupDialog::Kind::ConfirmWarning;
            StartupDialog startup(kind, QStringLiteral("Startup"), QStringLiteral("Message"));
            QCOMPARE(startup.status(), QQuickView::Ready);
            bool interacted = false;
            TestSupport::ModalDialogResponse<StartupDialog> answer([&](StartupDialog &prompt) {
                QVERIFY(QTest::qWaitForWindowExposed(&prompt));
                if (notice)
                    QVERIFY(TestSupport::clickDialogButton(
                        prompt, QCoreApplication::translate("QPlatformTheme", "OK")));
                else {
                    const auto cancel = QCoreApplication::translate("QPlatformTheme", "Cancel");
                    QTRY_VERIFY(prompt.activeFocusItem() &&
                                prompt.activeFocusItem()->property("text").toString() == cancel);
                    QTest::keyClick(&prompt, Qt::Key_Return);
                }
                QVERIFY(!prompt.isVisible());
                interacted = true;
            });
            QCOMPARE(startup.exec(), notice);
            QVERIFY(interacted);
        }
    }
}

void ApplicationGuiTests::dialogButtonBoxDoesNotCloseProgressOnCancel() {
    class RunningTask final : public Task {
    public:
        QSemaphore finish;
        void runTask() override {
            setStatus({.progress = 25, .maximum = 50, .title = QStringLiteral("Import"),
                       .message = QStringLiteral("Decoding vocals")});
            finish.acquire();
        }
    } task;
    taskManager->addTask(&task);
    const auto release = qScopeGuard([&] {
        task.finish.release();
        taskManager->wait();
        taskManager->removeTask(&task);
    });
    TaskDialog dialog(&task, true, true);
    QSignalSpy canceled(&dialog, &ProgressDialog::canceled);
    dialog.show();
    taskManager->startTask(&task);
    QTRY_VERIFY(dialog.isExposed() && dialog.description() == QStringLiteral("Decoding vocals"));
    auto *progress = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                                 QAccessible::ProgressBar);
    QVERIFY(progress && progress->valueInterface());
    QCOMPARE(progress->valueInterface()->currentValue().toDouble(), 25.0);
    QVERIFY(TestSupport::clickDialogButton(dialog, ProgressDialog::tr("Hide")));
    QVERIFY(!dialog.isVisible());
    QVERIFY(!task.terminated());
    dialog.show();
    QVERIFY(TestSupport::clickDialogButton(dialog, ProgressDialog::tr("Cancel")));
    QCOMPARE(canceled.count(), 1);
    QVERIFY(task.terminated());
    QVERIFY(dialog.isVisible());
    task.finish.release();
    QTRY_VERIFY(task.stopped() && !dialog.isVisible());
}
