#include "EditorInputSurface.h"

#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QWidget>

EditorInputSurface::EditorInputSurface(QWidget *widget) : m_widget(widget) {}
EditorInputSurface::EditorInputSurface(QQuickItem *item) : m_item(item) {}

QObject *EditorInputSurface::object() const {
    return m_item ? static_cast<QObject *>(m_item.data()) : m_widget.data();
}

bool EditorInputSurface::isVisible() const {
    if (m_widget)
        return m_widget->isVisible();
    const auto *window = renderWindow();
    return m_item && m_item->isVisible() && window && window->isVisible();
}

QPointF EditorInputSurface::mapFromGlobal(const QPointF &position) const {
    return m_item ? m_item->mapFromGlobal(position) : m_widget->mapFromGlobal(position);
}

QPointF EditorInputSurface::mapToGlobal(const QPointF &position) const {
    return m_item ? m_item->mapToGlobal(position) : m_widget->mapToGlobal(position);
}

QPointF EditorInputSurface::mapToScene(const QPointF &position) const {
    return m_item ? m_item->mapToScene(position) : position;
}

QWindow *EditorInputSurface::renderWindow() const {
    if (m_widget)
        return m_widget->window()->windowHandle();
    auto *quick = m_item ? m_item->window() : nullptr;
    if (quick) {
        if (auto *renderWindow = QQuickRenderControl::renderWindowFor(quick))
            return renderWindow;
    }
    return quick;
}

void EditorInputSurface::setCursor(const QCursor &cursor) const {
    if (m_item)
        m_item->setCursor(cursor);
    else if (m_widget)
        m_widget->setCursor(cursor);
}

void EditorInputSurface::unsetCursor() const {
    if (m_item)
        m_item->unsetCursor();
    else if (m_widget)
        m_widget->unsetCursor();
}
