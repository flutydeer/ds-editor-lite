#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include <QContextMenuEvent>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace TestSupport {
    inline PianoRollCanvasItem *pianoCanvas(QObject &owner) {
        return owner.findChild<PianoRollCanvasItem *>();
    }

    class PianoRollWindow final : public QQuickWindow {
    public:
        PianoRollWindow() { m_view.attachQuickPresentation(contentItem()); }
        PianoRollView &view() { return m_view; }

    private:
        PianoRollView m_view;
    };

    inline QPoint pianoPoint(const PianoRollCanvasItem &canvas, double projectTick, double key) {
        return {qRound((projectTick - canvas.startTick()) * canvas.width() /
                       (canvas.endTick() - canvas.startTick())),
                qRound(canvas.height() / 2.0 + (canvas.centerKeyIndex() - key) *
                                                   ClipEditorGlobal::noteHeight * canvas.scaleY())};
    }

    inline void pianoMouseClick(QQuickItem *item, Qt::MouseButton button,
                                Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mouseClick(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void pianoMouseDClick(QQuickItem *item, Qt::MouseButton button,
                                 Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mouseDClick(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void pianoMousePress(QQuickItem *item, Qt::MouseButton button,
                                Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mousePress(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void pianoMouseRelease(QQuickItem *item, Qt::MouseButton button,
                                  Qt::KeyboardModifiers modifiers, QPointF point = {}) {
        QTest::mouseRelease(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void requestPianoMenu(QQuickItem &item, QPointF point) {
        QContextMenuEvent event(QContextMenuEvent::Mouse, item.mapToScene(point).toPoint(),
                                item.mapToGlobal(point).toPoint());
        QCoreApplication::sendEvent(item.window(), &event);
    }
}
