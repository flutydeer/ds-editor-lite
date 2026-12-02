#ifndef EDITORRHIWIDGET_H
#define EDITORRHIWIDGET_H

#include "EditorCanvasFrame.h"

#include <QElapsedTimer>
#include <QQuickWidget>

class EditorCanvasItem;

class EditorRhiWidget : public QQuickWidget {
    Q_OBJECT

public:
    ~EditorRhiWidget() override;
    void requestFrame();

signals:
    void backendFailed(const QString &reason);
    void frameSubmitted();

protected:
    EditorRhiWidget(QString diagnosticsTag, EditorCanvasItem *canvas, QWidget *parent);
    EditorCanvasItem *canvasItem() const;
    void requestSnapshot();
    void ensureSnapshot() const;
    [[nodiscard]] QPointF physicalWindowOffset() const;
    [[nodiscard]] QSize physicalViewportSize() const;
    void requestBackendFailure(const QString &reason);
    bool event(QEvent *event) override;
    virtual void onDevicePixelRatioChanged();

private:
    void recordFrameTiming();
    EditorCanvasItem *const m_canvas;
    const QString m_diagnosticsTag;
    QMetaObject::Connection m_frameConnection;
    QElapsedTimer m_lastFrame;
    QVector<double> m_intervals, m_preparation;
    bool m_failureRequested = false;
};

// Connects canvases whose snapshot and input still belong to the enclosing widget.
class EditorSnapshotWidget : public EditorRhiWidget {
protected:
    explicit EditorSnapshotWidget(QString diagnosticsTag, QWidget *parent = nullptr);
    ~EditorSnapshotWidget() override;
    virtual void rebuildSnapshot(EditorRhiFrameData &frame) = 0;
    virtual void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const = 0;

private:
    class Canvas;
};

#endif // EDITORRHIWIDGET_H
