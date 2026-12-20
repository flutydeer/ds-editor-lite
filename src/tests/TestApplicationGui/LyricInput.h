#pragma once

#include "Modules/FillLyric/Views/LyricInputItem.h"
#include "../TestSupport/QuickItems.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QQuickItem>
#include <QtTest/QTest>

class LyricDialog;

namespace LyricInput {
    QString commandLabel(bool importing);
    bool canImport(LyricDialog &dialog);
    void answerPreviewQuestion(LyricDialog &owner, bool yes);
    void splitIntoPreview(LyricDialog &dialog, const QString &lyric, int splitMode,
                          bool singleWord = false);

    inline QQuickItem *item(QQuickItem *view, const QString &name) {
        if (!view)
            return nullptr;
        if (auto *control = view->findChild<QQuickItem *>(name))
            return control;
        return TestSupport::findQuickItem(view, [&name](const QQuickItem *child) {
            return child->objectName() == name;
        });
    }

    inline void click(QQuickItem *view, QQuickItem *control) {
        QVERIFY(view && control && control->window() && control->window() == view->window());
        auto *window = control->window();
        QTRY_VERIFY(control->isVisible() && control->isEnabled());
        QTRY_VERIFY2(window->isExposed() && view->isVisible() && !control->size().isEmpty() &&
                         QRect(QPoint(), window->size()).contains(TestSupport::quickCenter(control)),
                     qPrintable(control->objectName()));
        QTest::mouseClick(window, Qt::LeftButton, {}, TestSupport::quickCenter(control));
    }

    inline void paste(QQuickItem *view, QQuickItem *field, const QString &text) {
        click(view, field);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY2(field->hasActiveFocus(), qPrintable(field->objectName()));
        QGuiApplication::clipboard()->setText(text);
        QTest::keySequence(field->window(), QKeySequence::SelectAll);
        QTest::keySequence(field->window(), QKeySequence::Paste);
        QTRY_COMPARE(field->property("text").toString(), text);
    }

    inline void choose(QQuickItem *view, QQuickItem *choice, int index) {
        QVERIFY(view && choice && choice->window() && choice->window() == view->window() &&
                index >= 0);
        auto *window = choice->window();
        choice->forceActiveFocus();
        QTRY_VERIFY(choice->hasActiveFocus());
        if (index == 0)
            QTest::keyClick(window, Qt::Key_Home);
        else if (index == choice->property("count").toInt() - 1)
            QTest::keyClick(window, Qt::Key_End);
        else {
            const int delta = index - choice->property("currentIndex").toInt();
            for (int i = 0; i < std::abs(delta); ++i)
                QTest::keyClick(window, delta > 0 ? Qt::Key_Down : Qt::Key_Up);
        }
    }
}
