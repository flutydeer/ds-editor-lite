#include "ReferenceNoteViews.h"

#include "NoteView.h"
#include "PitchEditorView.h"
#include "EditPitchAnchorHandler.h"
#include "PronunciationView.h"
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/Support/MathUtils.h>

NoteView *ReferenceNoteViews::buildNoteView(const Note &note) {
    const auto noteView = new NoteView(note.id());
    noteView->setPronunciationView(new PronunciationView(note.id()));
    noteView->setRStart(note.localStart());
    noteView->setLength(note.length());
    noteView->setKeyIndex(note.keyIndex());
    noteView->setLyric(note.lyric());
    const auto original = note.pronunciation().original;
    const auto edited = note.pronunciation().edited;
    const auto isEdited = note.pronunciation().isEdited();
    noteView->setPronunciation(isEdited ? edited : original, isEdited);
    noteView->setOverlapped(note.overlapped());
    return noteView;
}

void ReferenceNoteViews::updateNoteTimeAndKey(NoteView &noteView, const Note &note) {
    noteView.setRStart(note.localStart());
    noteView.setLength(note.length());
    noteView.setKeyIndex(note.keyIndex());
}

void ReferenceNoteViews::updateNoteWord(NoteView &noteView, const Note &note) {
    noteView.setLyric(note.lyric());
    const auto original = note.pronunciation().original;
    const auto edited = note.pronunciation().edited;
    const auto isEdited = note.pronunciation().isEdited();
    noteView.setPronunciation(isEdited ? edited : original, isEdited);
}

void ReferenceNoteViews::updatePitch(const Param::Type paramType, const Param &param,
                                              PitchEditorView &pitchEditor) {
    QList<DrawCurve *> drawCurves;
    if (paramType == Param::Original) {
        for (const auto curve : param.curves(Param::Original))
            if (curve->type() == Curve::Draw) {
                MathUtils::binaryInsert(drawCurves, static_cast<DrawCurve *>(curve));
            }
        pitchEditor.loadOriginal(drawCurves);
    } else {
        for (const auto curve : param.curves(Param::Edited))
            if (curve->type() == Curve::Draw)
                MathUtils::binaryInsert(drawCurves, static_cast<DrawCurve *>(curve));
        pitchEditor.loadEdited(drawCurves);
    }
}

void ReferenceNoteViews::updateAnchorPitch(const Param &param,
                                                    EditPitchAnchorHandler &handler) {
    QList<AnchorCurve *> anchorCurves;
    for (const auto curve : param.curves(Param::Edited)) {
        if (curve->type() == Curve::Anchor)
            anchorCurves.append(static_cast<AnchorCurve *>(curve));
    }
    handler.loadFromModel(anchorCurves);
}
