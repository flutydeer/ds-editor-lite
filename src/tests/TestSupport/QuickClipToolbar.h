#pragma once
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include <QInputMethodEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport::ClipBar {
    inline QQuickItem *byIndex(ClipEditorToolBarView &host, const char *method, int index) {
        QVariant result;
        if (!host.quickContent() ||
            !QMetaObject::invokeMethod(host.quickContent(), method, Q_RETURN_ARG(QVariant, result),
                                       Q_ARG(QVariant, QVariant(index))))
            return nullptr;
        return qobject_cast<QQuickItem *>(result.value<QObject *>());
    }

    inline QQuickItem *control(ClipEditorToolBarView &host, const QString &name) {
        const auto controls =
            host.quickContent() ? host.quickContent()->property("specs").toList() : QVariantList{};
        for (qsizetype i = 0; i < controls.size(); ++i)
            if (controls[i].toMap().value("name").toString() == name)
                return byIndex(host, "itemAt", int(i));
        return nullptr;
    }

    inline QQuickItem *more(ClipEditorToolBarView &host, int group = 0) {
        return byIndex(host, "moreAt", group);
    }

    inline QObject *popup(ClipEditorToolBarView &host, int group = 0) {
        const auto *anchor = more(host, group);
        return anchor ? anchor->property("popup").value<QObject *>() : nullptr;
    }

    inline void click(ClipEditorToolBarView &host, QQuickItem *item, bool twice = false) {
        if (!item || !item->window())
            return;
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        if (item->window() == host.quickWindow()) {
            if (twice) {
                QTest::mouseDClick(&host, Qt::LeftButton, {}, point);
                QTest::mouseRelease(&host, Qt::LeftButton, {}, point);
            } else
                QTest::mouseClick(&host, Qt::LeftButton, {}, point);
        } else {
            if (twice) {
                QTest::mouseDClick(item->window(), Qt::LeftButton, {}, point);
                QTest::mouseRelease(item->window(), Qt::LeftButton, {}, point);
            } else
                QTest::mouseClick(item->window(), Qt::LeftButton, {}, point);
        }
    }

    inline QQuickItem *field(QQuickItem *cell) {
        auto *item = cell && cell->window() ? cell->window()->activeFocusItem() : nullptr;
        return item && item->objectName() == QStringLiteral("inlineEditTextField") ? item : nullptr;
    }

    inline void type(QQuickItem *field, const QString &text) {
        QInputMethodEvent input;
        input.setCommitString(text);
        QCoreApplication::sendEvent(field, &input);
    }

    inline void key(ClipEditorToolBarView &host, QQuickItem *control, Qt::Key key) {
        if (control->window() == host.quickWindow())
            QTest::keyClick(&host, key);
        else
            QTest::keyClick(control->window(), key);
    }
}
