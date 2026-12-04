#pragma once
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include <QInputMethodEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport::ClipBar {
    class Window final : public QQuickWindow {
    public:
        explicit Window(QPoint offset = {}) : m_slot(contentItem()) {
            m_slot.setPosition(offset);
            m_slot.setHeight(m_toolbar.sizeHint().height());
            const auto resizeToolbar = [this, offset] {
                m_slot.setWidth(qMax(0, width() - 2 * offset.x()));
            };
            connect(this, &QWindow::widthChanged, this, resizeToolbar);
            resizeToolbar();
            m_toolbar.attachQuickPresentation(&m_slot);
        }

        ClipEditorToolBarView &toolbar() { return m_toolbar; }

    private:
        QQuickItem m_slot;
        ClipEditorToolBarView m_toolbar;
    };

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

    inline void click(ClipEditorToolBarView &, QQuickItem *item, bool twice = false) {
        if (!item || !item->window())
            return;
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        if (twice) {
            QTest::mouseDClick(item->window(), Qt::LeftButton, {}, point);
            QTest::mouseRelease(item->window(), Qt::LeftButton, {}, point);
        } else {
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

    inline void key(ClipEditorToolBarView &, QQuickItem *control, Qt::Key key) {
        QTest::keyClick(control->window(), key);
    }
}
