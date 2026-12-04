#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"

#include "UI/Dialogs/Base/Dialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/OKCancelDialog.h"
#include "UI/Dialogs/Base/ProgressDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Window/DetachedPanelWindow.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QApplication>
#include <QInputDialog>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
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
        QVERIFY(ok->isDefault());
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
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;
    Dialog dialog(host.window.get());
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
    auto *surface = dialog.buttonBar()->control(*ok);
    QVERIFY(surface);
    QSignalSpy clicks(surface, SIGNAL(clicked()));
    const QPoint location = ok->mapTo(&dialog, ok->rect().center());
    QTest::mouseClick(dialog.windowHandle(), Qt::LeftButton, Qt::NoModifier, location);
    QTRY_COMPARE(saves, 2);
    QCOMPARE(clicks.count(), 1);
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

void ApplicationGuiTests::dialogSurfacesKeepTheActiveEditorTheme_data() {
    QTest::addColumn<bool>("detached");
    QTest::newRow("main-window") << false;
    QTest::newRow("detached-editor") << true;
}

void ApplicationGuiTests::dialogSurfacesKeepTheActiveEditorTheme() {
    QFETCH(bool, detached);
    auto *theme = ThemeManager::instance();
    const auto previousTheme = theme->currentThemeId();
    const auto restoreTheme = qScopeGuard([&] { theme->applyThemePreference(previousTheme); });
    QVERIFY(theme->applyTheme(ThemeIds::defaultThemeId()));
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;

    QWindow *owner = host.window.get();
    if (detached) {
        auto *bottom = host.window->findChild<BottomPanelView *>();
        QVERIFY(bottom);
        emit bottom->detachRequested();
        owner = host.window->detachedPanelWindow();
        QVERIFY(owner && QTest::qWaitForWindowExposed(owner));
    }

    MessageDialog dialog(QStringLiteral("Save changes"), QStringLiteral("Save this project?"),
                         owner);
    dialog.addAccentButton(QStringLiteral("Save"), 1, QDialogButtonBox::AcceptRole);
    dialog.addButton(QStringLiteral("Cancel"), 2, QDialogButtonBox::RejectRole);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCOMPARE(dialog.windowHandle()->transientParent(), owner);

    QInputDialog input(&dialog);
    input.setLabelText(QStringLiteral("Name"));
    input.setWindowModality(Qt::WindowModal);
    input.show();
    QVERIFY(QTest::qWaitForWindowExposed(&input));
    QCOMPARE(input.windowHandle()->transientParent(), dialog.windowHandle());
    auto *label = input.findChild<QLabel *>();
    QVERIFY(label && label->isVisible());

    const auto pixelAt = [](QWidget &widget, QPoint logical) {
        const auto image = widget.grab().toImage();
        const auto pixel = (QPointF(logical) * image.devicePixelRatio()).toPoint();
        return image.valid(pixel) ? image.pixelColor(pixel) : QColor();
    };
    auto *footer = dialog.buttonBar();
    QVERIFY(footer->contentItem()->window());
    const auto themePixel = [theme](const QString &name) {
        return QColor::fromRgba(theme->semanticColor(name).rgba());
    };
    const auto checkColors = [&](const QColor &expectedFooter) {
        const auto dialogBackground = themePixel(QStringLiteral("surface.window"));
        const QPoint bodyMargin(4, dialog.body()->geometry().center().y());
        QTRY_COMPARE(pixelAt(dialog, bodyMargin), dialogBackground);
        const QPoint footerMargin(4, footer->geometry().center().y());
        QTRY_COMPARE(pixelAt(dialog, footerMargin), expectedFooter);
        QTRY_COMPARE(pixelAt(input, QPoint(4, input.height() / 2)), dialogBackground);
        QTRY_COMPARE(label->palette().color(label->foregroundRole()),
                     themePixel(QStringLiteral("text.primary")));
    };
    checkColors(QColor(18, 20, 25));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(theme->applyTheme(ThemeIds::lightThemeId()));
    checkColors(QColor(243, 245, 249));
}

void ApplicationGuiTests::messageDialogRolesPreserveResultAndDefault_data() {
    dialogButtonRolesFollowPlatformLayout_data();
}

void ApplicationGuiTests::nativeQuickWindowCanActivateTheSameDialogCommands() {
    Dialog dialog;
    auto *save = new AccentButton(QStringLiteral("&Save"));
    auto *cancel = new Button(QStringLiteral("Cancel"));
    dialog.setPositiveButton(save);
    dialog.setNegativeButton(cancel);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *bar = dialog.buttonBar();
    auto *content = bar->contentItem();
    QVERIFY(content);
    auto *button = bar->control(*save);
    QVERIFY(button);
    QSignalSpy activated(save, &Button::clicked);
    QSignalSpy rejected(&dialog, &QDialog::rejected);
    QQuickWindow native;
    native.resize(bar->size());
    auto *previousParent = content->parentItem();
    content->setParentItem(native.contentItem());
    const auto restore = qScopeGuard([&] { content->setParentItem(previousParent); });
    native.show();
    QVERIFY(QTest::qWaitForWindowExposed(&native));
    native.requestActivate();
    QTRY_VERIFY(native.isActive());
    QTRY_VERIFY(button->width() > 0 && button->isVisible());
    const auto center = button->mapToScene(button->boundingRect().center()).toPoint();
    QTest::mouseClick(&native, Qt::LeftButton, Qt::NoModifier, center);
    QCOMPARE(activated.count(), 1);
    button->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&native, Qt::Key_Space);
    QCOMPARE(activated.count(), 2);
    QTest::keyClick(&native, Qt::Key_Return);
    QCOMPARE(activated.count(), 3);
    save->setEnabled(false);
    QTest::mouseClick(&native, Qt::LeftButton, Qt::NoModifier, center);
    QCOMPARE(activated.count(), 3);
    QTest::keyClick(&native, Qt::Key_Escape);
    QTRY_COMPARE(rejected.count(), 1);
}

void ApplicationGuiTests::messageDialogRolesPreserveResultAndDefault() {
    QFETCH(int, policy);
    QFETCH(bool, acceptOnRight);
    const auto applyPolicy = [policy](MessageDialog &dialog) {
        auto *box = dialog.buttonBar()->buttonBox();
        // A production box receives its policy once, in its constructor.
        // Polish before replacing that policy so Qt also relayouts this test box.
        box->ensurePolished();
        box->setStyleSheet(QStringLiteral("QDialogButtonBox { button-layout: %1; }").arg(policy));
    };
    MessageDialog dialog(QStringLiteral("Confirm"), QStringLiteral("Message"));
    applyPolicy(dialog);
    dialog.addButton(QStringLiteral("Cancel"), 42, QDialogButtonBox::RejectRole);
    dialog.addAccentButton(QStringLiteral("Proceed"), 7, QDialogButtonBox::AcceptRole);
    auto *box = dialog.buttonBar()->buttonBox();
    Button *cancel = nullptr;
    Button *proceed = nullptr;
    for (auto *button : box->buttons()) {
        if (box->buttonRole(button) == QDialogButtonBox::RejectRole)
            cancel = qobject_cast<Button *>(button);
        else
            proceed = qobject_cast<Button *>(button);
    }
    QVERIFY(cancel);
    QVERIFY(proceed);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY(cancel->isDefault()); // Preserve the original first-added default.
    QTRY_COMPARE(proceed->geometry().center().x() > cancel->geometry().center().x(), acceptOnRight);
    QTimer::singleShot(0, proceed, &Button::click);
    QCOMPARE(dialog.exec(), 7); // IDs are independent of layout positions and roles.

    MessageDialog escaped;
    applyPolicy(escaped);
    escaped.addAccentButton(QStringLiteral("OK"), 7, QDialogButtonBox::AcceptRole);
    QTimer::singleShot(0, &escaped, [&] { QTest::keyClick(&escaped, Qt::Key_Escape); });
    QCOMPARE(escaped.exec(), -1);

    MessageDialog keyboard;
    applyPolicy(keyboard);
    keyboard.addButton(QStringLiteral("Cancel"), 42, QDialogButtonBox::RejectRole);
    keyboard.addAccentButton(QStringLiteral("Proceed"), 7, QDialogButtonBox::AcceptRole);
    QTimer::singleShot(0, &keyboard, [&] { QTest::keyClick(&keyboard, Qt::Key_Return); });
    QCOMPARE(keyboard.exec(), 42); // The layout must not make Enter destructive.
}

void ApplicationGuiTests::dialogButtonBoxDoesNotCloseProgressOnCancel() {
    ProgressDialog dialog(true, true);
    QSignalSpy canceled(&dialog, &ProgressDialog::canceled);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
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
    cancel->click();
    QCOMPARE(canceled.count(), 1);
    QVERIFY(dialog.isVisible());
    hide->click();
    QVERIFY(!dialog.isVisible());
}
