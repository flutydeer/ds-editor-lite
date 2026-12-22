#include "TrackClipGesture.h"
#include "ClipHandleGeometry.h"
#include "TrackCanvasItem.h"
#include "TrackClipLayer.h"
#include "Controller/EditorViewController.h"
#include "Controller/TrackController.h"
#include "Global/AppGlobal.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorViewportController.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Utils/ClipResizeUtils.h>

#include <QMouseEvent>
#include <algorithm>
#include <cmath>

TrackClipGesture::TrackClipGesture(TrackCanvasItem &canvas,
                                   const EditorViewportController &viewport)
    : m_canvas(canvas), m_viewport(viewport),
      m_modifierWatcher(
          nullptr, [this, context = SingletonRegistry::current()](Qt::KeyboardModifiers modifiers) {
              const SingletonRegistry::Scope scope(context);
              if (m_dragSession.active())
                  update(m_lastPointerPosition, modifiers);
          }) {
}

void TrackClipGesture::synchronize(const QList<int> &ids) {
    m_selectionModel.synchronize(ids);
}

void TrackClipGesture::clearSelection() {
    m_selectionModel.cancelPress();
    syncSelection({});
}

bool TrackClipGesture::active() const {
    return m_dragSession.active() || m_rubberBand.has_value();
}

bool TrackClipGesture::extendsScene() const {
    return m_dragSession.active() &&
           m_dragSession.gesture() != ClipSelectionDrag::Gesture::ResizeLeft;
}

Qt::Orientations TrackClipGesture::autoScrollAxes() const {
    if (!active())
        return {};
    if (m_rubberBand || m_dragSession.gesture() == ClipSelectionDrag::Gesture::Move)
        return Qt::Horizontal | Qt::Vertical;
    return Qt::Horizontal;
}

const ClipSelectionDrag::Placement *TrackClipGesture::placement(int clipId, bool copy) const {
    if (copy != m_copyDrag)
        return nullptr;
    const auto it = m_placements.constFind(clipId);
    return it == m_placements.cend() ? nullptr : &it.value();
}

bool TrackClipGesture::hasMovedClips() const {
    return !m_copyDrag && !m_placements.isEmpty();
}

void TrackClipGesture::beginRubberBand(const QPointF &position) {
    clearSelection();
    m_rubberBand = QRectF(m_viewport.viewportToScene(position), QSizeF(0, 0));
}

std::optional<QRectF> TrackClipGesture::selectionRect() const {
    if (!m_rubberBand)
        return std::nullopt;
    return m_rubberBand->normalized();
}

void TrackClipGesture::continueAfterScroll(const QPointF &position) {
    update(position, m_dragModifiers);
}

void TrackClipGesture::release() {
    if (m_rubberBand) {
        m_selectionModel.cancelPress();
        commitRubberBandSelection();
        m_rubberBand.reset();
    } else if (m_dragSession.active()) {
        commitDrag();
    }
}

void TrackClipGesture::commitRubberBandSelection() {
    const auto selection = m_rubberBand->normalized();
    QList<int> ids;
    const auto &tracks = appModel->tracks();
    for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        for (const auto *clip : tracks.at(trackIndex)->clips()) {
            if (selection.intersects(TrackClipLayer::modelRect(
                    m_viewport, Clip::ClipCommonProperties(*clip), trackIndex))) {
                ids.append(clip->id());
            }
        }
    }
    // The first selected clip owns the current track. Both canvases pick front to back.
    std::reverse(ids.begin(), ids.end());
    syncSelection(ids);
}

int TrackClipGesture::dragRowAt(const QPointF &viewportPosition) const {
    const auto unit = m_viewport.sceneYToUnit(m_viewport.viewportToScene(viewportPosition).y());
    if (unit < 0.0)
        return -1;
    // The append row is row `size`; the empty area below it clamps here too.
    return std::min(static_cast<int>(std::floor(unit)),
                    static_cast<int>(appModel->tracks().size()));
}

void TrackClipGesture::beginClipDrag(const TrackClipSnapshot &clip, const QMouseEvent *event,
                                     double dpr) {
    Track *track = nullptr;
    const auto modelClip = appModel->findClipById(clip.id, track);
    if (!modelClip || !track)
        return;
    const auto modelRect =
        ClipHandleGeometry::viewportModelRect(clip.modelPhysicalRect, m_viewport.offset(), dpr);
    const auto selected = appStatus->selectedClips.get();
    const auto handlesActive =
        ClipHandleGeometry::frameVisible(EditorPointer::touchAffordanceActive(),
                                         int(selected.size()), clip.titleEditing) &&
        selected.contains(clip.id);
    const auto edge = ClipHandleGeometry::resizeEdgeAt(
        event->position(), modelRect, EditorPointer::resizeTolerance(), handlesActive);
    auto gesture = ClipSelectionDrag::Gesture::Move;
    if (edge == EditorResizeUtils::HorizontalEdge::Left)
        gesture = ClipSelectionDrag::Gesture::ResizeLeft;
    else if (edge == EditorResizeUtils::HorizontalEdge::Right)
        gesture = ClipSelectionDrag::Gesture::ResizeRight;

    m_lastPointerPosition = event->position();
    m_dragAnchorId = clip.id;
    m_dragTrackIndex = appModel->tracks().indexOf(track);
    QList<ClipSelectionDrag::ClipState> states;
    captureSelectionStates(states);
    ClipSelectionDrag::Session::Environment environment;
    // One row past the last track: dragging a clip there creates that track.
    environment.rowCount = static_cast<int>(appModel->tracks().size()) + 1;
    environment.timeline = &appModel->timeline();
    environment.gridStepAt = [this](const int tick) { return m_canvas.snapStep(tick); };
    const auto pressScene = m_viewport.viewportToScene(event->position());
    m_dragSession.begin(gesture, m_dragAnchorId, states, environment,
                        m_viewport.sceneXToTick(pressScene.x()), m_dragTrackIndex);
    if (!m_dragSession.active()) {
        m_selectionModel.cancelPress();
        reset();
        return;
    }
    m_dragModifiers = event->modifiers();
    m_copyDrag = false;
    m_modifierWatcher.setEnabled(true);
    m_placements.clear();

    auto clipIds = appStatus->selectedClips.get();
    if (clipIds.isEmpty())
        clipIds.append(clip.id);
    m_dragSessionId =
        editSessionManager->beginTransaction(AppStatus::EditObjectType::Clip, clip.id, clipIds);
    appStatus->currentEditObject = AppStatus::EditObjectType::Clip;
}

void TrackClipGesture::update(const QPointF &position, const Qt::KeyboardModifiers modifiers) {
    if (m_rubberBand) {
        m_rubberBand->setBottomRight(m_viewport.viewportToScene(position));
        m_canvas.scheduleSnapshot();
        return;
    }
    if (!m_dragSession.active())
        return;
    m_lastPointerPosition = position;
    m_dragModifiers = modifiers;
    const auto scene = m_viewport.viewportToScene(position);
    // Ctrl turns a move into a copy, the way the office suites do it: the
    // selection stays where it is and a duplicate follows the pointer. Resizing
    // has no duplicate form, so the flag only follows move gestures.
    const auto copyDrag = m_dragSession.gesture() == ClipSelectionDrag::Gesture::Move &&
                          modifiers.testFlag(Qt::ControlModifier);
    // A pointer above the lanes keeps the last row it was over, so the block
    // stops at the track range instead of jumping to the opposite end. Below
    // the last track the virtual append row is a real target: the block may
    // enter it, and the commit creates that track. A copy has no row to create,
    // so it stops at the last real track instead.
    auto trackIndex = dragRowAt(position);
    if (copyDrag && trackIndex >= appModel->tracks().size())
        trackIndex = static_cast<int>(appModel->tracks().size()) - 1;
    if (trackIndex >= 0)
        m_dragTrackIndex = trackIndex;
    // Alt suspends snapping for the gesture, so the two modifiers combine: a
    // Ctrl drag parks the copies on unsnapped positions while Alt is held.
    const auto copyRowLimit = copyDrag ? static_cast<int>(appModel->tracks().size()) : -1;
    if (!m_dragSession.update(m_viewport.sceneXToTick(scene.x()), m_dragTrackIndex,
                              modifiers.testFlag(Qt::AltModifier), copyRowLimit))
        return;
    setCopyDrag(copyDrag);
    applyDragPlacements(m_dragSession.placements());
    m_canvas.scheduleSnapshot();
}

void TrackClipGesture::setCopyDrag(const bool copy) {
    if (m_copyDrag == copy)
        return;
    m_copyDrag = copy;
    // The originals are back on their model geometry and the anchor track keeps
    // the colour it started on until the copies actually land.
    if (copy)
        restoreAnchorTrackColor();
    m_canvas.scheduleSnapshot();
}

bool TrackClipGesture::selectDuplicatedClips(const QList<ClipGeometryEdit> &edits,
                                             const QList<int> &copies) {
    if (copies.isEmpty())
        return false;
    // The anchor's copy keeps the bottom panel on what the gesture created.
    auto anchorIndex = -1;
    for (qsizetype index = 0; index < edits.size() && index < copies.size(); ++index) {
        if (edits.at(index).clipId == m_dragAnchorId) {
            anchorIndex = static_cast<int>(index);
            break;
        }
    }
    const auto anchorCopy = anchorIndex >= 0 ? copies.at(anchorIndex) : copies.constFirst();
    syncSelection(copies, anchorIndex >= 0 ? edits.at(anchorIndex).trackIndex : -1);
    trackController->setActiveClip(anchorCopy);
    return true;
}

QList<int> TrackClipGesture::orderedClipIds() const {
    QList<int> ids;
    for (const auto *track : appModel->tracks())
        for (const auto *clip : track->clips())
            ids.append(clip->id());
    return ids;
}

void TrackClipGesture::captureSelectionStates(QList<ClipSelectionDrag::ClipState> &states) const {
    const auto &tracks = appModel->tracks();
    for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        const auto *track = tracks.at(trackIndex);
        for (const auto *clip : track->clips()) {
            if (!appStatus->selectedClips.get().contains(clip->id()))
                continue;

            ClipSelectionDrag::ClipState state;
            state.clipId = clip->id();
            state.trackIndex = trackIndex;
            state.properties = Clip::ClipCommonProperties(*clip);
            if (const auto *singing = qobject_cast<const SingingClip *>(clip)) {
                state.lengthResizable = true;
                state.contentLength = ClipResizeUtils::furthestContentEnd(
                    singing->notes().begin(), singing->notes().end(), AppGlobal::ticksPerWholeNote,
                    [](const Note *note) { return note->localStart() + note->length(); });
            }
            if (const auto *audio = qobject_cast<const AudioClip *>(clip);
                audio && audio->hasRealTimeAnchor()) {
                // The planner re-projects the millisecond truth, so it has to carry it.
                state.realTimeAnchored = true;
                state.properties.trimStartMs = audio->trimStartMs();
                state.properties.playLengthMs = audio->playLengthMs();
                state.properties.materialLengthMs = audio->materialLengthMs();
            }
            states.append(state);
        }
    }
}

void TrackClipGesture::applyDragPlacements(const QList<ClipSelectionDrag::Placement> &placements) {
    m_placements.clear();
    for (const auto &placement : placements)
        m_placements.insert(placement.clipId, placement);
    // A copy gesture leaves every clip on its own track, so the anchor keeps the
    // track colour it started on.
    if (m_copyDrag)
        return;
    for (const auto &placement : placements) {
        if (placement.clipId != m_dragAnchorId)
            continue;
        previewAnchorTrackColor(placement.trackIndex);
        break;
    }
}

void TrackClipGesture::previewAnchorTrackColor(const int trackIndex) const {
    if (trackIndex < 0 || trackIndex >= appModel->tracks().size())
        return;
    editorViewController->previewActiveClipTrackColor(
        appModel->tracks().at(trackIndex)->colorIndex());
}

void TrackClipGesture::restoreAnchorTrackColor() const {
    for (const auto &original : m_dragSession.originals()) {
        if (original.clipId != m_dragAnchorId)
            continue;
        previewAnchorTrackColor(original.trackIndex);
        return;
    }
}

int TrackClipGesture::nudgeStep() const {
    const auto &selected = appStatus->selectedClips.get();
    auto tick = 0;
    if (!selected.isEmpty()) {
        if (const auto *clip = appModel->findClipById(selected.constFirst()))
            tick = clip->start() + clip->clipStart();
    }
    return m_canvas.snapStep(tick);
}

void TrackClipGesture::nudgeSelection(const int deltaTicks, const int deltaTracks) const {
    if (deltaTicks == 0 && deltaTracks == 0)
        return;
    trackController->nudgeSelectedClips(deltaTicks, deltaTracks);
}

void TrackClipGesture::commitDrag() {
    const auto committed = m_dragSession.moved();
    const auto copyDrag = committed && m_copyDrag;
    auto selectionAssigned = false;
    if (committed) {
        const auto placements = m_dragSession.placements();
        QList<ClipGeometryEdit> edits;
        edits.reserve(placements.size());
        for (const auto &placement : placements)
            edits.append({placement.clipId, placement.trackIndex, placement.properties});
        if (!edits.isEmpty()) {
            if (copyDrag) {
                // One command for the whole gesture: the copies land together
                // and one undo takes them back.
                const auto copies = trackController->onDuplicateClips(edits);
                if (copies.size() == edits.size()) {
                    // Duplicating a selection replaces it with the copies it
                    // produced, so the next gesture grabs the new clips.
                    selectionAssigned = selectDuplicatedClips(edits, copies);
                } else {
                    syncSelection(appStatus->selectedClips.get());
                }
            } else if (m_dragSession.gesture() == ClipSelectionDrag::Gesture::Move) {
                trackController->onMoveClips(edits);
            } else {
                trackController->onResizeClips(edits);
            }
        }
        // The committed track colour stays on the bottom panel: the active clip now lives there.
    } else {
        restoreAnchorTrackColor();
    }
    finishDragSession(committed ? EditSessionEndReason::Commit : EditSessionEndReason::Discard);
    if (selectionAssigned) {
        m_selectionModel.cancelPress();
    } else {
        // A plain click on a clip that was already part of the selection collapses it to that clip,
        // matching how notes and parameter anchors behave.
        const auto collapsed = m_selectionModel.release(appStatus->selectedClips.get(), committed);
        if (collapsed != appStatus->selectedClips.get())
            syncSelection(collapsed);
    }
    reset();
}

void TrackClipGesture::cancel() {
    if (m_dragSession.active()) {
        restoreAnchorTrackColor();
        finishDragSession(EditSessionEndReason::Discard);
    }
    m_selectionModel.cancelPress();
    reset();
}

void TrackClipGesture::reset() {
    m_rubberBand.reset();
    m_copyDrag = false;
    m_modifierWatcher.setEnabled(false);
    m_placements.clear();
    m_dragSession.reset();
    m_dragAnchorId = -1;
    m_dragTrackIndex = -1;
}

void TrackClipGesture::finishDragSession(const EditSessionEndReason reason) {
    if (m_dragSessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == m_dragSessionId) {
        editSessionManager->endTransaction(m_dragSessionId, reason);
    }
    m_dragSessionId = 0;
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

bool TrackClipGesture::updateClipSelection(const TrackClipSnapshot &clip,
                                           const Qt::KeyboardModifiers modifiers) {
    const auto result = m_selectionModel.press(appStatus->selectedClips.get(), orderedClipIds(),
                                               clip.id, modifiers);
    const auto targetSelected = result.targetSelected;
    syncSelection(result.selection, targetSelected ? clip.trackIndex : -1);
    if (!targetSelected)
        return false;
    // A Ctrl press that only deselects on release must not move the active clip.
    if (!result.deselectOnRelease)
        trackController->setActiveClip(clip.id);
    return true;
}

void TrackClipGesture::syncSelection(const QList<int> &ids, const int preferredTrack) {
    trackController->selectClipsAndTrack(ids, preferredTrack);
    // Keep the range anchor in step with the platform selection. Clearing the selection through the
    // blank canvas has to drop the anchor too, otherwise a later Shift click ranges from a clip
    // that is not selected any more.
    m_selectionModel.synchronize(ids);
}
