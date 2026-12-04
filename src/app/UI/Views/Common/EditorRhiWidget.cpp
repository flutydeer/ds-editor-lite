#include "EditorRhiWidget.h"

#include "EditorCanvasDiagnostics.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include <QEvent>
#include <QMouseEvent>
#include <utility>

EditorRhiWidget::EditorRhiWidget(QString diagnosticsTag, EditorCanvasItem *canvas, QWidget *parent,
                                 bool detachable)
    : QQuickWidget(parent), m_canvas(canvas) {
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    bindEditorCanvasDiagnostics(*m_canvas, std::move(diagnosticsTag));
    connect(m_canvas, &EditorCanvasItem::frameSubmitted, this, &EditorRhiWidget::frameSubmitted);
    connect(m_canvas, &EditorCanvasItem::backendFailed, this, &EditorRhiWidget::backendFailed);
    connect(this, &QQuickWidget::sceneGraphError, m_canvas,
            [canvas](QQuickWindow::SceneGraphError, const QString &reason) {
                canvas->reportBackendFailure(reason);
            });
    if (detachable)
        m_presentation = new QuickWidgetPresentation(*this, *m_canvas);
    else
        setContent({}, nullptr, m_canvas);
    installEventFilter(this);
}

EditorCanvasItem *EditorRhiWidget::canvasItem() const {
    return m_canvas;
}

QuickWidgetPresentation *EditorRhiWidget::presentation() const {
    return m_presentation;
}

EditorRhiWidget::~EditorRhiWidget() {
    removeEventFilter(this);
    disconnect(m_canvas, nullptr, this, nullptr);
}

void EditorRhiWidget::requestFrame() {
    m_canvas->requestFrame();
}

bool EditorRhiWidget::event(QEvent *event) {
    // QQuickWidget sends Leave directly to its offscreen window. The editor also
    // owns hover feedback on the widget, including the keyboard and note tooltip.
    if (event->type() == QEvent::Leave)
        leaveEvent(event);
    const auto handled = QQuickWidget::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange && m_canvas)
        m_canvas->requestSnapshot();
    return handled;
}

bool EditorRhiWidget::eventFilter(QObject *watched, QEvent *event) {
    if (watched == this && m_canvas->handleScrollBarEvent(event))
        return true;
    if (watched == this && m_canvas->routesScrollBarEvent(event)) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            QQuickWidget::mouseDoubleClickEvent(static_cast<QMouseEvent *>(event));
            return true;
        }
        return QQuickWidget::event(event);
    }
    return QQuickWidget::eventFilter(watched, event);
}
