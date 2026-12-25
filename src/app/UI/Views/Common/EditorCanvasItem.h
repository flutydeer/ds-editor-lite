#ifndef EDITORCANVASITEM_H
#define EDITORCANVASITEM_H

#include "EditorCanvasFrame.h"

#include <QElapsedTimer>
#include "UI/Quick/PixelAlignment.h"
#include <QFont>

class EditorScrollBars;

// The GUI thread prepares the frame during polish. Scene graph synchronization
// reads only this snapshot, including when a window has its own render thread.
class EditorCanvasItem : public PixelAlignedItem {
    Q_OBJECT
public:
    explicit EditorCanvasItem(QQuickItem *parent = nullptr);
    ~EditorCanvasItem() override;
    void requestSnapshot();
    void ensureSnapshot();
    void requestFrame();
    void setDiagnosticsEnabled(bool enabled);
    void reportBackendFailure(const QString &reason);
    void setPreparationTimingEnabled(bool enabled) { m_measurePreparation = enabled; }
    bool preparationTimingEnabled() const { return m_measurePreparation; }
    double preparationTimeMs() const { return m_preparationMs; }
    void setCanvasFont(const QFont &font);
    const QFont &canvasFont() const { return m_font; }
    bool routesScrollBarEvent(QEvent *event) const;
    bool handleScrollBarEvent(QEvent *event) const;
    [[nodiscard]] bool isHorizontalScrollBarInteracting() const;

signals:
    void backendFailed(const QString &reason);
    void frameSubmitted();

protected:
    EditorScrollBars &createScrollBars();
    [[nodiscard]] qreal deviceScale() const;
    [[nodiscard]] QSize physicalViewportSize() const;
    [[nodiscard]] QPointF physicalWindowOffset() const;
    void appendPlayhead(QVector<EditorOverlayRect> &rects, qreal viewportX,
                        const QColor &color) const;
    void appendSplitIndicator(QVector<EditorSolidVertex> &vertices, qreal physicalX,
                              qreal physicalTop, qreal physicalBottom) const;
    void appendPreviousPlayhead(QVector<EditorSolidVertex> &vertices, qreal physicalSceneX,
                                QPointF physicalScroll, const QColor &color);

    struct RasterCoordinates {
        QPointF windowPixelOrigin;
        QPointF rasterCamera;
        QPointF sceneGraphCamera;
    };
    [[nodiscard]] RasterCoordinates rasterCoordinates(QPointF physicalCamera = {}) const;
    virtual void rebuildSnapshot(EditorCanvasFrame &frame) = 0;
    void requestSceneOverlay();

    virtual void rebuildSceneOverlay(QVector<EditorSolidVertex> &) {
    }

    virtual void appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const = 0;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void watchRenderWindow(QQuickWindow *window);
    void recordFrameTiming();

    EditorScrollBars *m_scrollBars = nullptr;
    EditorCanvasFrame m_frame;
    QVector<EditorOverlayRect> m_playhead;
    quint64 m_revision = 0;
    quint64 m_overlayRevision = 0;
    qreal m_dpr = 1.0;
    QFont m_font;
    struct {
        qreal center = 0;
        qreal top = 0;
        qreal dpr = 0;
        qreal logicalHeight = 0;
        int pixelHeight = 0;
        QVector<QPair<QRect, float>> runs;
    } m_previousStroke;
    bool m_snapshotDirty = true;
    bool m_overlayDirty = false;
    bool m_measurePreparation = false;
    double m_preparationMs = 0;
    QMetaObject::Connection m_frameConnection;
    QMetaObject::Connection m_errorConnection;
    QElapsedTimer m_lastFrame;
    QVector<double> m_frameIntervals;
    QVector<double> m_framePreparation;
    bool m_diagnosticsEnabled = false;
    bool m_failureRequested = false;
};

#endif // EDITORCANVASITEM_H
