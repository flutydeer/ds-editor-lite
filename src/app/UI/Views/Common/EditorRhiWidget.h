#ifndef EDITORRHIWIDGET_H
#define EDITORRHIWIDGET_H

#include <QElapsedTimer>
#include <QQuickWidget>

class EditorCanvasItem;
class QuickWidgetPresentation;

class EditorRhiWidget : public QQuickWidget {
    Q_OBJECT

public:
    ~EditorRhiWidget() override;
    void requestFrame();

signals:
    void backendFailed(const QString &reason);
    void frameSubmitted();

protected:
    EditorRhiWidget(QString diagnosticsTag, EditorCanvasItem *canvas, QWidget *parent,
                    bool detachable = false);
    EditorCanvasItem *canvasItem() const;
    QuickWidgetPresentation *presentation() const;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void requestBackendFailure(const QString &reason);
    void recordFrameTiming();
    EditorCanvasItem *const m_canvas;
    QuickWidgetPresentation *m_presentation = nullptr;
    const QString m_diagnosticsTag;
    QMetaObject::Connection m_frameConnection;
    QElapsedTimer m_lastFrame;
    QVector<double> m_intervals, m_preparation;
    bool m_failureRequested = false;
};

#endif // EDITORRHIWIDGET_H
