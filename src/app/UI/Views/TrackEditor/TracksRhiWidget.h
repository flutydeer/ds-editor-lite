#ifndef TRACKSRHIWIDGET_H
#define TRACKSRHIWIDGET_H

#include "TrackCanvasItem.h"
#include "UI/Views/Common/EditorRhiWidget.h"

class EditorRhiScrollBarController;

class TracksRhiWidget final : public EditorRhiWidget, public ITrackEditorPreviewHost {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_canvas, QColor backgroundColor READ backgroundColor WRITE setBackgroundColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor barLineColor READ barLineColor WRITE setBarLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor beatLineColor READ beatLineColor WRITE setBeatLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor commonLineColor READ commonLineColor WRITE setCommonLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor playPosIndicatorColor READ playPosIndicatorColor WRITE setPlayPosIndicatorColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor lastPlayPosIndicatorColor READ lastPlayPosIndicatorColor WRITE
                   setLastPlayPosIndicatorColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor selectedTrackColor READ selectedTrackColor WRITE setSelectedTrackColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor clipSelectedBorderColor READ clipSelectedBorderColor WRITE
                   setClipSelectedBorderColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor rubberBandBorderColor READ rubberBandBorderColor WRITE setRubberBandBorderColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor rubberBandFillColor READ rubberBandFillColor WRITE setRubberBandFillColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor dropHighlightColor READ dropHighlightColor WRITE setDropHighlightColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor dropIndicatorColor READ dropIndicatorColor WRITE setDropIndicatorColor)

public:
    explicit TracksRhiWidget(QWidget *parent = nullptr);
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
    void scheduleSnapshot();

signals:
    void scaleChanged(double horizontal, double vertical);
    void visibleRectChanged(const QRectF &rect);
    void sizeChanged(QSize size);
    void timeRangeChanged(double startTick, double endTick);
    void verticalOffsetChanged(double value);
    void setPositionTriggered(double tick);
    void contextMenuRequested(const TrackEditorMenuContext &context);
    void autoPageTurnAvailabilityChanged(bool available);
    // Emitted when an external file drag is dropped on the canvas. Phase 1
    // only resolves the drop slot; actual import is wired up in later phases.
    void externalDropRequested(const TrackDropSlot &slot, const QList<QUrl> &urls);

protected:
    bool event(QEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    TrackCanvasItem *const m_canvas;
    EditorRhiScrollBarController *const m_scrollBars;
};

#endif // TRACKSRHIWIDGET_H
