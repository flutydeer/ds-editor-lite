#pragma once

#include "Modules/FillLyric/Widgets/LyricBaseWidget.h"
#include <QApplication>
#include <QClipboard>
#include <QQuickItem>
#include <QtTest/QTest>

namespace LyricInput {
    inline QQuickItem *item(FillLyric::LyricBaseWidget *view, const QString &name) {
        return view && view->rootObject() ? view->rootObject()->findChild<QQuickItem *>(name)
                                          : nullptr;
    }

    inline void click(FillLyric::LyricBaseWidget *view, QQuickItem *control) {
        QVERIFY(view && control);
        QTRY_VERIFY(control->isVisible() && control->isEnabled());
        const auto center = control->mapToScene(QPointF(control->width() / 2, control->height() / 2)).toPoint();
        QVERIFY2(view->rect().contains(center), qPrintable(control->objectName()));
        QTest::mouseClick(view, Qt::LeftButton, {}, center);
    }

    inline void paste(FillLyric::LyricBaseWidget *view, QQuickItem *field, const QString &text) {
        click(view, field);
        QTRY_VERIFY2(field->hasActiveFocus(), qPrintable(field->objectName()));
        QApplication::clipboard()->setText(text);
        QTest::keySequence(view, QKeySequence::SelectAll);
        QTest::keySequence(view, QKeySequence::Paste);
        QTRY_COMPARE(field->property("text").toString(), text);
    }

    inline void choose(FillLyric::LyricBaseWidget *view, QQuickItem *choice, int index) {
        QVERIFY(view && choice && index >= 0);
        view->setFocus();
        choice->forceActiveFocus();
        QTRY_VERIFY(choice->hasActiveFocus());
        if (index == 0)
            QTest::keyClick(view, Qt::Key_Home);
        else if (index == choice->property("count").toInt() - 1)
            QTest::keyClick(view, Qt::Key_End);
        else {
            const int delta = index - choice->property("currentIndex").toInt();
            for (int i = 0; i < std::abs(delta); ++i)
                QTest::keyClick(view, delta > 0 ? Qt::Key_Down : Qt::Key_Up);
        }
    }
}
