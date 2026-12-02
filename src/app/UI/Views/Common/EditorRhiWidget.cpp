#include "EditorRhiWidget.h"

#include "EditorCanvasItem.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/Support/ObjectContext.h>

#include <QEvent>
#include <algorithm>
#include <utility>

class EditorSnapshotWidget::Canvas final : public EditorCanvasItem {
public:
    void rebuildSnapshot(EditorRhiFrameData &frame) override {
        if (host)
            host->rebuildSnapshot(frame);
    }
    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const override {
        if (host)
            host->appendPlaybackOverlay(rects);
    }
    EditorSnapshotWidget *host = nullptr;
};

EditorSnapshotWidget::EditorSnapshotWidget(QString diagnosticsTag, QWidget *parent)
    : EditorRhiWidget(std::move(diagnosticsTag), new Canvas, parent) {
    static_cast<Canvas *>(canvasItem())->host = this;
}

EditorSnapshotWidget::~EditorSnapshotWidget() {
    static_cast<Canvas *>(canvasItem())->host = nullptr;
}

EditorRhiWidget::EditorRhiWidget(QString diagnosticsTag, EditorCanvasItem *canvas, QWidget *parent)
    : QQuickWidget(parent), m_canvas(canvas), m_diagnosticsTag(std::move(diagnosticsTag)) {
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    const auto updateTiming = [this] {
        m_canvas->setPreparationTimingEnabled(appOptions->developer()->enableDiagnostics);
    };
    updateTiming();
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [updateTiming](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::DeveloperOptions)
                                   updateTiming();
                           });
    connect(m_canvas, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        disconnect(m_frameConnection);
        if (window) {
            m_frameConnection = connect(window, &QQuickWindow::afterFrameEnd, this, [this, window] {
                if (window != m_canvas->window())
                    return;
                const auto api = window->rendererInterface()->graphicsApi();
                if (api == QSGRendererInterface::Software || api == QSGRendererInterface::Null) {
                    requestBackendFailure(
                        QStringLiteral("The editor scene needs an RHI graphics device"));
                    return;
                }
                recordFrameTiming();
                emit frameSubmitted();
            });
        }
    });
    connect(this, &QQuickWidget::sceneGraphError, this,
            [this](QQuickWindow::SceneGraphError, const QString &reason) {
                requestBackendFailure(reason);
            });
    setContent({}, nullptr, m_canvas);
}

void EditorRhiWidget::recordFrameTiming() {
    if (!appOptions->developer()->enableDiagnostics) {
        m_lastFrame.invalidate();
        m_intervals.clear();
        m_preparation.clear();
        return;
    }
    if (m_lastFrame.isValid()) {
        const double ms = m_lastFrame.nsecsElapsed() / 1.0e6;
        if (ms < 500.0) {
            m_intervals.append(ms);
            m_preparation.append(m_canvas->preparationTimeMs());
        }
    }
    m_lastFrame.start();
    if (m_intervals.size() < 120)
        return;
    std::sort(m_intervals.begin(), m_intervals.end());
    std::sort(m_preparation.begin(), m_preparation.end());
    qInfo().noquote() << QStringLiteral("[%1Stats] intervalMs p50=%2 p95=%3 p99=%4 prepareMs p95=%5")
                             .arg(m_diagnosticsTag)
                             .arg(m_intervals.at(59), 0, 'f', 2)
                             .arg(m_intervals.at(113), 0, 'f', 2)
                             .arg(m_intervals.at(118), 0, 'f', 2)
                             .arg(m_preparation.at(113), 0, 'f', 2);
    m_intervals.clear();
    m_preparation.clear();
}

EditorCanvasItem *EditorRhiWidget::canvasItem() const {
    return m_canvas;
}

EditorRhiWidget::~EditorRhiWidget() {
    disconnect(m_canvas, nullptr, this, nullptr);
    disconnect(m_frameConnection);
}

void EditorRhiWidget::requestSnapshot() {
    m_canvas->requestSnapshot();
}

void EditorRhiWidget::ensureSnapshot() const {
    m_canvas->ensureSnapshot();
}

void EditorRhiWidget::requestFrame() {
    m_canvas->requestFrame();
}

QPointF EditorRhiWidget::physicalWindowOffset() const {
    return mapTo(window(), QPointF()) * devicePixelRatioF();
}

QSize EditorRhiWidget::physicalViewportSize() const {
    return size() * devicePixelRatioF();
}

void EditorRhiWidget::requestBackendFailure(const QString &reason) {
    if (m_failureRequested)
        return;
    m_failureRequested = true;
    qCritical().noquote() << QStringLiteral("[%1] %2").arg(m_diagnosticsTag, reason);
    QMetaObject::invokeMethod(this, [this, reason] { emit backendFailed(reason); },
                              Qt::QueuedConnection);
}

bool EditorRhiWidget::event(QEvent *event) {
    // QQuickWidget sends Leave directly to its offscreen window. The editor also
    // owns hover feedback on the widget, including the keyboard and note tooltip.
    if (event->type() == QEvent::Leave)
        leaveEvent(event);
    const auto handled = QQuickWidget::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange && m_canvas)
        onDevicePixelRatioChanged();
    return handled;
}

void EditorRhiWidget::onDevicePixelRatioChanged() {
    requestSnapshot();
}
