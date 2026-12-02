#ifndef EDITORCANVASITEM_H
#define EDITORCANVASITEM_H

#include "EditorCanvasFrame.h"

#include <QQuickItem>

// The GUI thread prepares the frame during polish. Scene graph synchronization
// reads only this snapshot, including when a window has its own render thread.
class EditorCanvasItem : public QQuickItem {
public:
    explicit EditorCanvasItem(QQuickItem *parent = nullptr);
    void requestSnapshot();
    void ensureSnapshot();
    void requestFrame();
    void setPreparationTimingEnabled(bool enabled) { m_measurePreparation = enabled; }
    double preparationTimeMs() const { return m_preparationMs; }

protected:
    virtual void rebuildSnapshot(EditorRhiFrameData &frame) = 0;
    virtual void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const = 0;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    EditorRhiFrameData m_frame;
    QVector<EditorRhiOverlayRect> m_overlay;
    quint64 m_revision = 0;
    qreal m_dpr = 1.0;
    bool m_snapshotDirty = true;
    bool m_measurePreparation = false;
    double m_preparationMs = 0;
};

#endif // EDITORCANVASITEM_H
