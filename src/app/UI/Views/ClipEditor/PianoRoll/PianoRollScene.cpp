#include "PianoRollScene.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "PianoRollCanvasItem.h"
#include "PianoRollCoord.h"
#include "Global/AppGlobal.h"
#include "UI/Views/Common/EditorPenController.h"
#include <lite/ProjectModel/AppModel/Note.h>
#include <algorithm>
#include <cmath>

using namespace ClipEditorGlobal;

PianoRollScene::PianoRollScene(PianoRollCanvasItem *item) : canvas(item), viewport(nullptr) {
    viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
    viewport.setScaleBounds(0.01, 5.0, 0.5, 8.0);
    viewport.setEnsureContentFillsViewport(true, true);
    viewport.setVerticalContent(128.0, noteHeight);
}

EditorPenEraser PianoRollScene::penEraserAction() const {
    return clip ? EditorPenPolicy::pianoRoll(editMode) : EditorPenEraser::Unsupported;
}

double PianoRollScene::horizontalScale() const {
    return viewport.horizontalScale();
}

double PianoRollScene::verticalScale() const {
    return viewport.verticalScale();
}

double PianoRollScene::horizontalOffset() const {
    return viewport.horizontalOffset();
}

double PianoRollScene::verticalOffset() const {
    return viewport.verticalOffset();
}

QSizeF PianoRollScene::scrollContentSize() const {
    return clip ? QSizeF(sceneWidth(), sceneHeight()) : canvas->size();
}

int PianoRollScene::effectiveSceneLength() const {
    return (clip ? clip->length() : 0) + sceneLengthExtension;
}

void PianoRollScene::setSceneLengthExtension(const int ticks) {
    const auto extension = std::max(0, ticks);
    if (sceneLengthExtension == extension)
        return;
    sceneLengthExtension = extension;
    viewport.setContentTickRange(0.0, effectiveSceneLength());
}

double PianoRollScene::startTick() const {
    return (clip ? clip->start() : 0) + viewport.startTick();
}

double PianoRollScene::endTick() const {
    return (clip ? clip->start() : 0) + viewport.endTick();
}

double PianoRollScene::topKeyIndex() const {
    return 127.0 - viewport.topUnit();
}

double PianoRollScene::bottomKeyIndex() const {
    return 127.0 - viewport.bottomUnit();
}

double PianoRollScene::centerKeyIndex() const {
    return PianoRollCoord::centerYToKeyIndex(viewport.state().centerUnit, 1.0);
}

QPointF PianoRollScene::scenePositionAt(const QPointF &viewportPosition) const {
    return viewport.viewportToScene(viewportPosition);
}

int PianoRollScene::keyAt(const QPointF &viewportPosition) const {
    const auto scene = viewport.viewportToScene(viewportPosition);
    return PianoRollCoord::keyForRow(viewport.sceneYToUnit(scene.y()));
}

double PianoRollScene::localTickAt(const QPointF &viewportPosition) const {
    return viewport.sceneXToTick(viewport.viewportToScene(viewportPosition).x());
}

// The erase action of the pen stroke in flight, or Unsupported when no pen
// erase stroke is running. The intent is process wide, so the armed tool
// has to answer for itself: only a tool that can erase sees anything.
EditorPenEraser PianoRollScene::penEraseIntent() const {
    if (!EditorPointer::isPenEraseIntentActive())
        return EditorPenEraser::Unsupported;
    return penEraserAction();
}

QFont PianoRollScene::lyricFont() const {
    QFont font;
    font.setPixelSize(std::max(1, noteFontPixelSize));
    return font;
}

QRectF PianoRollScene::noteViewportRect(const Note *note) const {
    if (!note)
        return {};
    return noteSceneRect(note).translated(-viewport.offset());
}

void PianoRollScene::scheduleSnapshot() const {
    canvas->requestSnapshot();
}

QRectF PianoRollScene::noteSceneRect(const Note *note) const {
    if (!note)
        return {};
    return noteSceneRect({note->id(), note->localStart(), note->length(), note->keyIndex()});
}

QRectF PianoRollScene::noteSceneRect(const EditorPreview::Note &note) const {
    return {viewport.tickToSceneX(note.rStart), viewport.unitToSceneY(127 - note.keyIndex),
            note.length * pixelsPerTick(), noteHeight * verticalScale()};
}

QRectF PianoRollScene::focusSceneRect(const HistoryFocus &focus, QList<int> *resolvedIds) const {
    QRectF bounds;
    for (const auto id : focus.objectIds) {
        if (const auto *note = clip->findNoteById(id)) {
            if (resolvedIds)
                resolvedIds->append(id);
            const auto rect = noteSceneRect(note);
            bounds = bounds.isNull() ? rect : bounds.united(rect);
        }
    }
    if (!bounds.isNull())
        return bounds;

    const auto localStart = focus.ticksAreLocal ? focus.tickStart : focus.tickStart - clip->start();
    const auto localEnd = focus.ticksAreLocal ? focus.tickEnd : focus.tickEnd - clip->start();
    const auto keyHeight = noteHeight * verticalScale();
    const auto top = (127.0 - focus.valueEnd) * keyHeight;
    const auto bottom = (127.0 - focus.valueStart) * keyHeight + keyHeight;
    return {localStart * pixelsPerTick(), top,
            std::max(1.0, (localEnd - localStart) * pixelsPerTick()),
            std::max(keyHeight, bottom - top)};
}

bool PianoRollScene::ensureSceneRectVisible(const QRectF &rect, const double xMargin,
                                            const double yMargin, const bool animated) {
    const auto bounds = rect.normalized();
    if (!bounds.isValid() || !std::isfinite(bounds.left()) || !std::isfinite(bounds.top()) ||
        !std::isfinite(bounds.right()) || !std::isfinite(bounds.bottom())) {
        return false;
    }
    return viewport.ensureVisible(bounds, xMargin, yMargin, animated);
}

double PianoRollScene::pixelsPerTick() const {
    return pixelsPerQuarterNote * horizontalScale() / AppGlobal::ticksPerQuarterNote;
}

double PianoRollScene::sceneWidth() const {
    return clip ? viewport.tickToSceneX(effectiveSceneLength()) : canvas->width();
}

double PianoRollScene::sceneHeight() const {
    return viewport.unitToSceneY(128.0);
}
