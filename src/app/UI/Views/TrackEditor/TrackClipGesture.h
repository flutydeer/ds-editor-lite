#pragma once

#include "ClipSelectionDrag.h"
#include "UI/Views/Common/EditorModifierWatcher.h"
#include "UI/Views/Common/EditorSelectionUtils.h"

#include <QHash>
#include <QRectF>
#include <optional>

class EditorViewportController;
class QMouseEvent;
class TrackCanvasItem;
struct TrackClipSnapshot;
struct ClipGeometryEdit;
enum class EditSessionEndReason;

// Owns the selection press, transient placements and transaction until release or cancellation.
class TrackClipGesture {
public:
    TrackClipGesture(TrackCanvasItem &canvas, const EditorViewportController &viewport);
    void synchronize(const QList<int> &ids);
    void clearSelection();
    bool updateClipSelection(const TrackClipSnapshot &clip, Qt::KeyboardModifiers modifiers);
    void beginClipDrag(const TrackClipSnapshot &clip, const QMouseEvent *event, double dpr);
    void beginRubberBand(const QPointF &position);
    void update(const QPointF &position, Qt::KeyboardModifiers modifiers);
    void continueAfterScroll(const QPointF &position);
    void release();
    void cancel();
    void finishDragSession(EditSessionEndReason reason);

    [[nodiscard]] bool active() const;
    [[nodiscard]] bool extendsScene() const;
    [[nodiscard]] Qt::Orientations autoScrollAxes() const;
    [[nodiscard]] std::optional<QRectF> selectionRect() const;
    [[nodiscard]] const ClipSelectionDrag::Placement *placement(int clipId, bool copy) const;
    [[nodiscard]] bool hasMovedClips() const;
    [[nodiscard]] int nudgeStep() const;
    void nudgeSelection(int deltaTicks, int deltaTracks) const;
    // Positions below the real tracks map to the virtual append row.
    [[nodiscard]] int dragRowAt(const QPointF &viewportPosition) const;

private:
    void reset();
    void commitDrag();
    void commitRubberBandSelection();
    // Switches the gesture between moving the selection and copying it. The
    // clips never move while copies are showing: only the ghost follows.
    void setCopyDrag(bool copy);
    // Hands the selection to the clips a copy gesture created, keeping the
    // gesture anchor active. Returns false when the model created nothing.
    bool selectDuplicatedClips(const QList<ClipGeometryEdit> &edits, const QList<int> &copies);
    void syncSelection(const QList<int> &ids, int preferredTrack = -1);
    [[nodiscard]] QList<int> orderedClipIds() const;
    void captureSelectionStates(QList<ClipSelectionDrag::ClipState> &states) const;
    void applyDragPlacements(const QList<ClipSelectionDrag::Placement> &placements);
    void previewAnchorTrackColor(int trackIndex) const;
    void restoreAnchorTrackColor() const;

    TrackCanvasItem &m_canvas;
    const EditorViewportController &m_viewport;
    std::optional<QRectF> m_rubberBand;
    QPointF m_lastPointerPosition;
    // The drag session computes per-clip targets for preview and commit.
    EditorSelectionUtils::OrderedSelectionModel m_selectionModel;
    ClipSelectionDrag::Session m_dragSession;
    QHash<int, ClipSelectionDrag::Placement> m_placements;
    int m_dragAnchorId = -1;
    int m_dragTrackIndex = -1;
    // A Ctrl drag copies the selection: the gesture plans the same placements,
    // but the canvas paints the originals where the model keeps them and adds a
    // translucent duplicate at each placement.
    bool m_copyDrag = false;
    // Last modifier state seen during the gesture. Auto scroll repaints without
    // a new pointer event, so it replays this instead of querying the keyboard.
    Qt::KeyboardModifiers m_dragModifiers;
    // Reports the modifier presses and releases that arrive while the gesture
    // owns the pointer but not the keyboard focus.
    EditorModifierWatcher m_modifierWatcher;
    quint64 m_dragSessionId = 0;
};
