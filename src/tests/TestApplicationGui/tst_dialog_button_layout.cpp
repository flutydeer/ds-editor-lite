#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"

#include "UI/Dialogs/Base/Dialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/OKCancelDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QPointer>
#include <QQuickItem>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QtTest/QTest>

void ApplicationGuiTests::dialogButtonRolesFollowPlatformLayout_data() {
    QTest::addColumn<int>("policy");
    QTest::addColumn<bool>("acceptOnRight");
    QTest::newRow("windows") << int(QDialogButtonBox::WinLayout) << false;
    QTest::newRow("macos") << int(QDialogButtonBox::MacLayout) << true;
    QTest::newRow("gnome") << int(QDialogButtonBox::GnomeLayout) << true;
}

void ApplicationGuiTests::dialogButtonRolesFollowPlatformLayout() {
    QFETCH(int, policy);
    QFETCH(bool, acceptOnRight);
    const auto previousTheme = ThemeManager::instance()->currentThemeId();
    const auto restoreTheme =
        qScopeGuard([&] { ThemeManager::instance()->applyThemePreference(previousTheme); });
    Dialog dialog;
    auto *box = new PlatformDialogButtonBox(QDialogButtonBox::ButtonLayout(policy), dialog.body());
    auto *layout = new QVBoxLayout(dialog.body());
    layout->addWidget(box);
    auto *ok = new AccentButton(QStringLiteral("OK"));
    auto *cancel = new Button(QStringLiteral("Cancel"));
    box->addButton(ok, QDialogButtonBox::AcceptRole);
    box->addButton(cancel, QDialogButtonBox::RejectRole);
    ok->setDefault(true);
    QSignalSpy confirmed(ok, &Button::clicked);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    // The first display must already use the policy, without a theme change
    // accidentally repairing the button box's cached initial layout.
    QCOMPARE(box->style()->styleHint(QStyle::SH_DialogButtonLayout, nullptr, box), policy);
    QTRY_COMPARE(ok->geometry().center().x() > cancel->geometry().center().x(), acceptOnRight);
    for (const auto &theme : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
        QVERIFY(ThemeManager::instance()->applyThemePreference(theme));
        QCOMPARE(box->style()->styleHint(QStyle::SH_DialogButtonLayout, nullptr, box), policy);
        QTRY_COMPARE(ok->geometry().center().x() > cancel->geometry().center().x(), acceptOnRight);
        QCOMPARE(box->buttonRole(ok), QDialogButtonBox::AcceptRole);
        confirmed.clear();
        QTest::keyClick(dialog.windowHandle(), Qt::Key_Return);
        QCOMPARE(confirmed.count(), 1);
    }
    auto *discard = new Button(QStringLiteral("Don't save"));
    box->addButton(discard, QDialogButtonBox::DestructiveRole);
    QTRY_VERIFY(discard->geometry().center().x() < cancel->geometry().center().x());
    QTRY_COMPARE(ok->geometry().center().x() > discard->geometry().center().x(), acceptOnRight);
    box->removeButton(ok);
    delete ok;
    box->removeButton(discard);
    delete discard;
    auto *openFolder = new AccentButton(QStringLiteral("Open Folder"));
    box->addButton(openFolder, QDialogButtonBox::ActionRole);
    openFolder->setDefault(true);
    QTRY_VERIFY(openFolder->geometry().center().x() < cancel->geometry().center().x());
    QVERIFY(openFolder->isDefault());
    PlatformDialogButtonBox native;
    QCOMPARE(native.style()->styleHint(QStyle::SH_DialogButtonLayout, nullptr, &native),
             int(PlatformDialogButtonBox::platformLayout()));
}

void ApplicationGuiTests::dialogButtonResetPreservesOwnershipAndCallbacks() {
    Dialog dialog;
    auto *ok = new AccentButton(QStringLiteral("&Save"));
    auto *discard = new Button(QStringLiteral("Don't save"));
    auto *cancel = new Button(QStringLiteral("Cancel"));
    QPointer<Button> guardedOk = ok;
    int saves = 0;
    connect(ok, &Button::clicked, &dialog, [&] { ++saves; });
    dialog.setPositiveButton(ok);
    dialog.setNegativeButton(discard, QDialogButtonBox::DestructiveRole);
    dialog.setNeutralButton(cancel, QDialogButtonBox::RejectRole);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *box = dialog.buttonBar()->buttonBox();
    QCOMPARE(box->buttons().size(), 3);
    QCOMPARE(box->buttonRole(discard), QDialogButtonBox::DestructiveRole);
    QVERIFY(ok->isDefault());
    const bool acceptOnRight =
        PlatformDialogButtonBox::platformLayout() != QDialogButtonBox::WinLayout;
    QTRY_COMPARE(ok->geometry().center().x() > cancel->geometry().center().x(), acceptOnRight);
    QCOMPARE(box->buttonRole(cancel), QDialogButtonBox::RejectRole);
    dialog.setPositiveButton(ok);
    QVERIFY(guardedOk);
    QCOMPARE(box->buttons().size(), 3);
    QVERIFY(ok->isVisible());
    QVERIFY(ok->isDefault());
    QTest::keyClick(ok, Qt::Key_Return);
    QCOMPARE(saves, 1);
    const QPoint location = ok->mapTo(&dialog, ok->rect().center());
    QTest::mouseClick(dialog.windowHandle(), Qt::LeftButton, Qt::NoModifier, location);
    QCOMPARE(saves, 2);
    if (!QKeySequence::mnemonic(ok->text()).isEmpty()) {
        QTest::keyClick(dialog.windowHandle(), Qt::Key_S, Qt::AltModifier);
        QTRY_COMPARE(saves, 3);
    }
    QVERIFY(dialog.isVisible()); // No implicit accepted -> accept connection.
    dialog.setNegativeButton(nullptr);
    QCOMPARE(box->buttons().size(), 2);
    QVERIFY(!discard->isVisible());
    dialog.setNegativeButton(discard, QDialogButtonBox::DestructiveRole);
    QVERIFY(discard->isVisible());
    QCOMPARE(box->buttons().size(), 3);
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
    dialog.addButton(QStringLiteral("Cancel"), 42, QDialogButtonBox::RejectRole);
    dialog.addAccentButton(QStringLiteral("Proceed"), 7, QDialogButtonBox::AcceptRole);
    const auto discardText = QStringLiteral("Discard all unsaved changes");
    dialog.addButton(discardText, 9, QDialogButtonBox::DestructiveRole);
    auto *box = dialog.bodyItem()->findChild<QQuickItem *>(QStringLiteral("DialogButtonBox"));
    QVERIFY(box && box->setProperty("buttonLayout", policy));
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
            QCOMPARE(gap, policy == QDialogButtonBox::MacLayout ? 40 : 12);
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
    QTRY_VERIFY(dialog.windowHandle()->isExposed() &&
                dialog.message() == QStringLiteral("Decoding vocals"));
    auto *progress = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                                 QAccessible::ProgressBar);
    QVERIFY(progress && progress->valueInterface());
    QCOMPARE(progress->valueInterface()->currentValue().toDouble(), 25.0);
    auto *box = dialog.buttonBar()->buttonBox();
    QAbstractButton *cancel = nullptr;
    QAbstractButton *hide = nullptr;
    for (auto *button : box->buttons()) {
        if (box->buttonRole(button) == QDialogButtonBox::RejectRole)
            cancel = button;
        else
            hide = button;
    }
    QVERIFY(cancel);
    QVERIFY(hide);
    const auto click = [&](QAbstractButton *button) {
        QTest::mouseClick(dialog.windowHandle(), Qt::LeftButton, Qt::NoModifier,
                          button->mapTo(&dialog, button->rect().center()));
    };
    click(hide);
    QVERIFY(!dialog.isVisible());
    QVERIFY(!task.terminated());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    click(cancel);
    QCOMPARE(canceled.count(), 1);
    QVERIFY(task.terminated());
    QVERIFY(dialog.isVisible());
    task.finish.release();
    QTRY_VERIFY(task.stopped() && !dialog.isVisible());
}
