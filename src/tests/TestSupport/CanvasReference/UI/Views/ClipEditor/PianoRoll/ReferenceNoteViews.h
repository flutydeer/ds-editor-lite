#pragma once

#include <lite/ProjectModel/AppModel/Params.h>

class EditPitchAnchorHandler;
class Note;
class NoteView;
class PitchEditorView;

namespace ReferenceNoteViews {
    NoteView *buildNoteView(const Note &note);
    void updateNoteTimeAndKey(NoteView &noteView, const Note &note);
    void updateNoteWord(NoteView &noteView, const Note &note);
    void updatePitch(Param::Type paramType, const Param &param, PitchEditorView &pitchEditor);
    void updateAnchorPitch(const Param &param, EditPitchAnchorHandler &handler);
}
