#include "tst_application_gui.h"
#include "../TestSupport/ClipboardSnapshot.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"

#include <QClipboard>
#include <QAccessible>
#include <QContextMenuEvent>
#include <QInputMethodEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest/QTest>

void ApplicationGuiTests::quickInlineTextSupportsCompositionClipboardAndNavigation() {
    TestSupport::ClipboardSnapshot previous;
    QQuickWindow window;
    window.resize(320, 100);
    auto *host = window.contentItem();
    QuickInlineTextEdit editor(host);
    window.show();
    window.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuickInlineTextEdit::Style style{Qt::white, Qt::black, Qt::cyan};
    style.accessibleName = QStringLiteral("Clip name");
    const QRectF band(25, 18, 180, 24);
    QSignalSpy submitted(&editor, &QuickInlineTextEdit::textSubmitted);
    QSignalSpy navigated(&editor, &QuickInlineTextEdit::navigationRequested);
    QSignalSpy cancelled(&editor, &QuickInlineTextEdit::editCancelled);
    QVERIFY(editor.showAt(band, QStringLiteral("Phrase"), QGuiApplication::font(), style, true));
    auto *field = window.activeFocusItem();
    QVERIFY(field);
    const auto *accessible = QAccessible::queryAccessibleInterface(field);
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), style.accessibleName);
    QCOMPARE(field->property("selectedText").toString(), QStringLiteral("Phrase"));
    const auto scene = field->mapToScene({12, 8}).toPoint();
    QContextMenuEvent context(QContextMenuEvent::Mouse, scene, window.mapToGlobal(scene));
    QGuiApplication::sendEvent(&window, &context);
    QTRY_VERIFY(field->property("menuVisible").toBool());
    QVERIFY(editor.isEditing());
    auto *menuWindow = &window;
    for (auto *top : QGuiApplication::topLevelWindows())
        if (top->isVisible() && top->type() == Qt::Popup)
            if (auto *popup = qobject_cast<QQuickWindow *>(top))
                menuWindow = popup;
    QTest::keyClick(menuWindow, Qt::Key_Escape);
    QTRY_VERIFY(!field->property("menuVisible").toBool());
    QTRY_VERIFY(field->hasActiveFocus());
    QCOMPARE(submitted.size(), 0);
    QCOMPARE(cancelled.size(), 0);
    QGuiApplication::clipboard()->setText(QStringLiteral("Clipboard text"));
    QTest::keySequence(&window, QKeySequence::Paste);
    QCOMPARE(field->property("text").toString(), QStringLiteral("Clipboard text"));
    QTest::keySequence(&window, QKeySequence::SelectAll);
    QInputMethodEvent composing(QStringLiteral("mi"), {});
    QGuiApplication::sendEvent(field, &composing);
    QCOMPARE(field->property("preeditText").toString(), QStringLiteral("mi"));
    QInputMethodEvent commit;
    const auto lyric = QString::fromUtf8("\xe3\x81\xbf");
    commit.setCommitString(lyric);
    QGuiApplication::sendEvent(field, &commit);
    QTest::keyClick(&window, Qt::Key_Return);
    QCOMPARE(submitted.size(), 1);
    QCOMPARE(submitted.takeFirst().at(0).toString(), lyric);
    QVERIFY(!editor.isEditing());

    for (const bool backwards : {false, true}) {
        QVERIFY(editor.showAt(band, lyric, QGuiApplication::font(), style, true));
        QTest::keyClick(&window, backwards ? Qt::Key_Backtab : Qt::Key_Tab);
        QCOMPARE(navigated.size(), 1);
        const auto args = navigated.takeFirst();
        QCOMPARE(args.at(0).toString(), lyric);
        QCOMPARE(args.at(1).toBool(), backwards);
        QVERIFY(!editor.isEditing());
    }
    QVERIFY(editor.showAt(band, lyric, QGuiApplication::font(), style));
    QTest::keyClick(&window, Qt::Key_Escape);
    QCOMPARE(cancelled.size(), 1);
    QCOMPARE(submitted.size(), 0);
    QVERIFY(!editor.isEditing());
}
