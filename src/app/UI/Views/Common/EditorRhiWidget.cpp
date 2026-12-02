#include "EditorRhiWidget.h"

#include "EditorCanvasItem.h"
#include "Model/AppOptions/AppOptions.h"

#include <QElapsedTimer>
#include <QEvent>

#include <algorithm>

class EditorRhiWidget::Canvas final : public EditorCanvasItem {
public:
    explicit Canvas(EditorRhiWidget *host) : host(host) {}

    void rebuildSnapshot(EditorRhiFrameData &frame) override {
        if (host)
            host->rebuildSnapshot(frame);
    }
    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const override {
        if (host)
            host->appendPlaybackOverlay(rects);
    }
    void updatePolish() override {
        if (!host || !appOptions->developer()->enableDiagnostics) {
            EditorCanvasItem::updatePolish();
            return;
        }
        QElapsedTimer timer;
        timer.start();
        EditorCanvasItem::updatePolish();
        lastPreparationMs = timer.nsecsElapsed() / 1.0e6;
    }
    void submitted() {
        if (!appOptions->developer()->enableDiagnostics) {
            lastFrame.invalidate();
            intervals.clear();
            preparation.clear();
            return;
        }
        if (lastFrame.isValid()) {
            const double ms = lastFrame.nsecsElapsed() / 1.0e6;
            if (ms < 500.0) {
                intervals.append(ms);
                preparation.append(lastPreparationMs);
            }
        }
        lastFrame.start();
        if (intervals.size() >= 120) {
            std::sort(intervals.begin(), intervals.end());
            std::sort(preparation.begin(), preparation.end());
            qInfo().noquote() << QStringLiteral("[%1Stats] intervalMs p50=%2 p95=%3 p99=%4 "
                                                "prepareMs p95=%5")
                                     .arg(host->m_diagnosticsTag)
                                     .arg(intervals.at(59), 0, 'f', 2)
                                     .arg(intervals.at(113), 0, 'f', 2)
                                     .arg(intervals.at(118), 0, 'f', 2)
                                     .arg(preparation.at(113), 0, 'f', 2);
            intervals.clear();
            preparation.clear();
        }
    }

    EditorRhiWidget *host;
    QElapsedTimer lastFrame;
    QVector<double> intervals;
    QVector<double> preparation;
    double lastPreparationMs = 0.0;
};

EditorRhiWidget::EditorRhiWidget(QString diagnosticsTag, QWidget *parent)
    : QQuickWidget(parent), m_canvas(new Canvas(this)),
      m_diagnosticsTag(std::move(diagnosticsTag)) {
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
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
                m_canvas->submitted();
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

EditorRhiWidget::~EditorRhiWidget() {
    m_canvas->host = nullptr;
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
