#pragma once

#include "Interface/EditorViewState.h"
#include "TrackEditorContextMenuController.h"
#include "TrackDropSlot.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include "UI/Views/Common/EditorCanvasItem.h"
#include "UI/Views/Common/EditorTouchTarget.h"

#include <lite/History/HistoryFocus.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <QUrl>

#include <memory>
#include <optional>

class QContextMenuEvent;
class QEvent;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QKeyEvent;
class QMouseEvent;
struct TrackClipSnapshot;
class QWheelEvent;

class TrackCanvasItem final : public EditorCanvasItem,
                              public ITrackEditorPreviewHost,
                              public EditorTouchTarget,
                              public EditorPenTarget {
    Q_OBJECT

public:
    explicit TrackCanvasItem(QQuickItem *parent = nullptr);
    ~TrackCanvasItem() override;

    [[nodiscard]] TrackPanelViewState viewState() const;
    bool centerAt(double tick, double trackIndex);
    bool setViewScale(double horizontalScale, double verticalScale);
    [[nodiscard]] HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, bool animated = true);
    [[nodiscard]] QRectF logicalVisibleRect() const;
    [[nodiscard]] double scaleX() const;
    [[nodiscard]] double scaleY() const;
    [[nodiscard]] double startTick() const;
    [[nodiscard]] double endTick() const;
    // Left margin in screen pixels before tick 0, forwarded to the viewport
    // controller so the playhead indicator never clips at the left edge.
    void setLeftMarginPx(double px);
    void showTrackPastePreview(const TrackPastePreviewData &data, int previewTick,
                               int baseTrackIndex) override;
    void clearTrackPastePreview() override;
    void showTrackSplitPreview(const TrackSplitPreviewData &data) override;
    void clearTrackSplitPreview() override;
    // WYSIWYG snap step at `tick` for the current zoom level.
    [[nodiscard]] int snapStep(int tick) const;
    // Commit an open inline clip title rename. No-op when nothing is renamed.
    void finishClipTitleEditing();
    // Drop an open rename without writing the model.
    void cancelClipTitleEditing();

    struct ClipPresentation {
        int id;
        IClip::ClipType type;
        int trackIndex;
        int contentStartTick;
        int contentLength;
        int visibleStartTick;
        int visibleEndTick;
        QRectF viewportRect;
        QRectF titleViewportRect;
        bool selected;
        bool active;
        bool titleEditing;
    };

    [[nodiscard]] std::optional<ClipPresentation> clipPresentation(int id) const;
    [[nodiscard]] QList<ClipPresentation> pastePreviewPresentations() const;
    [[nodiscard]] int clipIdAt(const QPointF &position) const;

    void setPresentationEnabled(bool enabled);
    void interruptNavigation();
    bool routePointerInput(QEvent *event);
    void setScrollOffset(const QPointF &offset);
    [[nodiscard]] QSizeF scrollContentSize() const;
    [[nodiscard]] QPointF scrollOffset() const;
    [[nodiscard]] QSizeF scrollSteps() const;
    bool inlineEditorContains(const QPointF &position) const;

public slots:
    void setSceneLength(int tick);
    void setPlaybackPosition(double tick);
    void setLastPlaybackPosition(double tick);
    void setAutoPageTurn(bool enabled);
    void onWheelHorScale(QWheelEvent *event);
    void onWheelVerScale(QWheelEvent *event);
    void onWheelHorScroll(QWheelEvent *event);
    void onWheelVerScroll(QWheelEvent *event);
    void setVerticalOffset(double value);
    void followListPan(double value);
    void scheduleSnapshot();

signals:
    void scrollMetricsChanged();
    void scaleChanged(double horizontal, double vertical);
    void visibleRectChanged(const QRectF &rect);
    void sizeChanged(QSize size);
    void timeRangeChanged(double startTick, double endTick);
    void verticalOffsetChanged(double value);
    void contextMenuRequested(const TrackEditorMenuContext &context);
    void autoPageTurnAvailabilityChanged(bool available);
    void externalDropRequested(const TrackDropSlot &slot, const QList<QUrl> &urls);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void updatePolish() override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool showContextMenu(QContextMenuEvent *event);
    void keyPressEvent(QKeyEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mouseUngrabEvent() override;

    // --- EditorTouchTarget ---
    void stopTouchViewportAnimation() override;
    Qt::Orientations panTouchViewportBy(QPointF deltaPixels, Qt::ScrollPhase phase) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;
    [[nodiscard]] ContentHit touchContentAt(const QPointF &viewportPosition) const override;
    [[nodiscard]] BlankDragAction touchBlankDragAction() const override;
    void cancelTouchPointerInteraction() override;
    // An open inline rename owns the touches that land on it.
    [[nodiscard]] bool touchRelayTextBegin(const QPointF &viewportPosition) override;
    void touchRelayTextMove(const QPointF &viewportPosition) override;
    void touchRelayTextEnd(const QPointF &viewportPosition) override;
    void touchRelayTextCancel() override;

    // --- EditorPenTarget ---
    // An eraser stroke on the arrangement must not start a clip gesture.
    [[nodiscard]] EditorPenEraser penEraserAction() const override;

private:
    [[nodiscard]] QList<QRectF> focusSceneRects(const HistoryFocus &focus) const;
    void rebuildSnapshot(EditorCanvasFrame &frame) override;
    void rebuildModelConnections();
    [[nodiscard]] double physicalViewportX(double tick, double dpr) const;
    void appendGrid(EditorCanvasFrame &frame, double dpr) const;
    void rebuildSceneOverlay(QVector<EditorSolidVertex> &vertices) override;
    void appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const override;
    void appendDropOverlay(EditorCanvasFrame &frame, double dpr) const;
    void appendSplitPreviewOverlay(EditorCanvasFrame &frame, double dpr) const;
    void beginClipTitleEdit(const TrackClipSnapshot &clip);
    [[nodiscard]] int trackIndexAt(const QPointF &viewportPosition) const;
    [[nodiscard]] int tickAt(const QPointF &viewportPosition) const;
    [[nodiscard]] int snapTick(int tick) const;
    void updateCursor(const QPointF &position);
    void handleAutoPageTurn(bool justEnabled = false);
    void updateAutoPageTurnAvailability();
    void applyTheme();
    void watchWindow(QQuickWindow *window);
    [[nodiscard]] int effectiveSceneLength() const;
    void setSceneLengthExtension(int ticks);
    void prepareDragAutoScroll(const QPointF &pressPosition);
    void disarmDragAutoScroll();
    void updateDragAutoScrollState(const QPointF &pointerPosition);
    void onDragAutoScrollFrame(double dtMs);

    // Map the drop to an existing track or the virtual append row.
    [[nodiscard]] std::optional<TrackDropSlot> dropSlotAt(const QPointF &viewportPosition) const;
    void updateExternalDropOverlay(const QPointF &viewportPosition);
    void endExternalDropOverlay();
    void updateExternalDropScrollState(const QPointF &viewportPosition);
    void onExternalDropScrollFrame(double dtMs);

    class Private;
    std::unique_ptr<Private> d;
};
