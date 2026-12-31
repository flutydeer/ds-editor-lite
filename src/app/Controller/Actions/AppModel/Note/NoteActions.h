#ifndef NOTEACTIONS_H
#define NOTEACTIONS_H

#include "EditNoteWordPropertiesAction.h"

#include <lite/History/ActionSequence.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/Note.h>

#include <QPair>

#include <memory>
#include <vector>

class SingingClip;
class Track;

class NoteActions : public ActionSequence {
    Q_OBJECT

public:
    // Returns whether the insertion also extends the clip.
    bool insertNotes(std::vector<std::unique_ptr<Note>> notes, SingingClip *clip, Track *track,
                     const QSet<Note *> &suppliedTimings = {});
    void removeNotes(const QList<Note *> &notes, SingingClip *clip);

    // Resize from left
    void editNotesStartAndLength(const QList<Note *> &notes, int delta, SingingClip *clip);

    // Resize from right
    void editNotesLength(const QList<Note *> &notes, int delta, SingingClip *clip, Track *track);

    // Move notes
    void editNotePosition(const QList<Note *> &notes, int deltaTick, int deltaKey,
                          SingingClip *clip, Track *track);

    // Edit lyrics, pronunciations and phonemes
    void editNotesWordProperties(const QList<Note *> &notes,
                                 const QList<Note::WordProperties> &args, SingingClip *clip,
                                 const QList<WordPropertyEditOptions> &options = {});

    void editNotePhonemeOffset(Note *note, const QList<int> &offsets, SingingClip *clip);

    // Reset (clear) the edited phoneme offsets of the given word roots
    void resetPhonemeOffsets(const QList<Note *> &notes, SingingClip *clip);

    // Split note
    void splitNote(Note *originalNote, std::unique_ptr<Note> newNote, int newLength,
                   SingingClip *clip);

    // Quantize: set absolute start/length values (per-note, not a uniform delta)
    void quantizeNotes(const QList<Note *> &notes, const QList<QPair<int, int>> &newStartLengths,
                       SingingClip *clip, Track *track);

    // Set absolute start/length values per note (shared-boundary resize)
    void editNotesGeometry(const QList<Note *> &notes, const QList<QPair<int, int>> &newStartLengths,
                           SingingClip *clip, Track *track);

private:
    bool addClipExtensionToFit(int contentEnd, SingingClip *clip, Track *track);
    void addGeometryChanges(const QList<Note *> &notes,
                            const QList<QPair<int, int>> &newStartLengths, SingingClip *clip,
                            Track *track);
};



#endif // NOTEACTIONS_H
