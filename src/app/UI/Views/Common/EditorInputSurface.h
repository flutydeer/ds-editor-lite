#pragma once

#include <QPointF>
#include <QPointer>

class QQuickItem;
class QCursor;
class QWidget;
class QWindow;

// Coordinate space and lifetime of the object receiving editor pointer events.
class EditorInputSurface {
public:
    EditorInputSurface(QWidget *widget);
    EditorInputSurface(QQuickItem *item);
    QObject *object() const;
    explicit operator bool() const { return object() != nullptr; }
    bool isVisible() const;
    QPointF mapFromGlobal(const QPointF &position) const;
    QPointF mapToGlobal(const QPointF &position) const;
    QPointF mapToScene(const QPointF &position) const;
    QWindow *renderWindow() const;
    void setCursor(const QCursor &cursor) const;
    void unsetCursor() const;

private:
    QPointer<QWidget> m_widget;
    QPointer<QQuickItem> m_item;
};
