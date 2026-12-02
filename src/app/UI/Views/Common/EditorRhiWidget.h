#ifndef EDITORRHIWIDGET_H
#define EDITORRHIWIDGET_H

#include "EditorCanvasFrame.h"

#include <QQuickWidget>

class EditorRhiWidget : public QQuickWidget {
    Q_OBJECT

public:
    explicit EditorRhiWidget(QString diagnosticsTag, QWidget *parent = nullptr);
    ~EditorRhiWidget() override;
    void requestFrame();

signals:
    void backendFailed(const QString &reason);
    void frameSubmitted();

protected:
    void requestSnapshot();
    void ensureSnapshot() const;
    virtual void rebuildSnapshot(EditorRhiFrameData &frame) = 0;
    virtual void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const = 0;
    [[nodiscard]] QPointF physicalWindowOffset() const;
    [[nodiscard]] QSize physicalViewportSize() const;
    void requestBackendFailure(const QString &reason);
    bool event(QEvent *event) override;
    virtual void onDevicePixelRatioChanged();

private:
    class Canvas;
    Canvas *m_canvas;
    const QString m_diagnosticsTag;
    QMetaObject::Connection m_frameConnection;
    bool m_failureRequested = false;
};

#endif // EDITORRHIWIDGET_H
