#include "NoteActions.h"

#include "EditNotePositionAction.h"
#include "EditNoteStartAndLengthAction.h"
#include "EditNotesLengthAction.h"
#include "EditNoteWordPropertiesAction.h"
#include "EditPhonemeOffsetAction.h"
#include "InsertNoteAction.h"
#include "QuantizeNotesAction.h"
#include "RemoveNoteAction.h"
#include "ResetPhonemeOffsetsAction.h"
#include "SplitNoteAction.h"
#include "Controller/Actions/AppModel/Clip/EditSingingClipPropertiesAction.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Utils/SingingClipRangeUtils.h>

#include <QCoreApplication>
#include <QSet>

#include <algorithm>
#include <limits>

#include <utility>

namespace {

    HistoryFocus noteFocus(const QList<Note *> &notes, SingingClip *clip, const int deltaTick = 0,
                           const int deltaKey = 0, const int deltaLength = 0,
                           const bool resizeStart = false) {
        HistoryFocus focus;
        focus.kind = HistoryFocusKind::PianoRollNotes;
        focus.containerId = clip ? clip->id() : -1;
        focus.ticksAreLocal = true;
        focus.tickStart = std::numeric_limits<double>::max();
        focus.tickEnd = std::numeric_limits<double>::lowest();
        focus.valueStart = std::numeric_limits<double>::max();
        focus.valueEnd = std::numeric_limits<double>::lowest();
        for (const auto note : notes) {
            if (!note)
                continue;
            auto start = note->localStart() + deltaTick;
            auto length = note->length() + deltaLength;
            if (resizeStart)
                length = note->length() - deltaTick;
            focus.objectIds.append(note->id());
            focus.tickStart = qMin(focus.tickStart, static_cast<double>(start));
            focus.tickEnd = qMax(focus.tickEnd, static_cast<double>(start + length));
            focus.valueStart =
                qMin(focus.valueStart, static_cast<double>(note->keyIndex() + deltaKey));
            focus.valueEnd = qMax(focus.valueEnd, static_cast<double>(note->keyIndex() + deltaKey));
        }
        if (focus.objectIds.isEmpty())
            focus.tickStart = focus.tickEnd = focus.valueStart = focus.valueEnd = 0;
        return focus;
    }

    HistoryFocus insertionOrRemovalFocus(const QList<Note *> &notes, SingingClip *clip) {
        auto focus = noteFocus(notes, clip);
        if (focus.objectIds.size() > 1) {
            focus.fallbackSpans.reserve(focus.objectIds.size());
            for (const auto *note : notes) {
                if (!note)
                    continue;
                const double start = note->localStart();
                focus.fallbackSpans.append({start, start + note->length(), note->keyIndex()});
            }
        }
        return focus;
    }

    bool visibleInClip(const Note &note, const SingingClip &clip) {
        return note.localStart() < clip.clipStart() + clip.clipLen() &&
               note.localStart() + note.length() > clip.clipStart();
    }

    int extendedNoteEnd(const QList<Note *> &notes, const SingingClip &clip, int delta) {
        if (delta <= 0)
            return 0;
        int end = 0;
        for (const auto *note : notes) {
            if (note && visibleInClip(*note, clip))
                end = std::max(end, note->localStart() + note->length() + delta);
        }
        return end;
    }

} // namespace

bool NoteActions::addClipExtensionToFit(const int contentEnd, SingingClip *clip, Track *track) {
    if (!clip || !track || contentEnd <= 0)
        return false;

    const auto oldProperties = Clip::ClipCommonProperties(*clip);
    // A split retains the complete material on both sides. Leave the cut in
    // place when the edited content stays inside a trimmed right edge.
    const int right = oldProperties.clipStart + oldProperties.clipLen;
    if (right < oldProperties.length && contentEnd < right)
        return false;
    auto newProperties = oldProperties;
    if (!SingingClipRangeUtils::extendRightToFit(newProperties, contentEnd))
        return false;

    addAction(EditSingingClipPropertiesAction::build(oldProperties, newProperties, clip, track));
    return true;
}

bool NoteActions::insertNotes(std::vector<std::unique_ptr<Note>> notes, SingingClip *clip,
                              Track *track, const QSet<Note *> &suppliedTimings) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Insert note(s)"));
    int contentEnd = 0;
    QList<Note *> inserted;
    inserted.reserve(static_cast<qsizetype>(notes.size()));
    for (const auto &note : notes) {
        inserted.append(note.get());
        contentEnd = std::max(contentEnd, note->localStart() + note->length());
    }
    const bool extended = addClipExtensionToFit(contentEnd, clip, track);
    addAction(new InsertNoteAction(std::move(notes), clip, suppliedTimings));
    const auto focus = insertionOrRemovalFocus(inserted, clip);
    setFocusTransition({focus, focus});
    return extended;
}

void NoteActions::removeNotes(const QList<Note *> &notes, SingingClip *clip) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Remove note(s)"));
    addAction(new RemoveNoteAction(notes, clip));
    const auto focus = insertionOrRemovalFocus(notes, clip);
    setFocusTransition({focus, focus});
}

void NoteActions::editNotesStartAndLength(const QList<Note *> &notes, const int delta,
                                          SingingClip *clip) {
    setTranslatableName("NoteActions",
                        QT_TRANSLATE_NOOP("NoteActions", "Edit note start and length"));
    addAction(new EditNoteStartAndLengthAction(notes, delta, clip));
    setFocusTransition({noteFocus(notes, clip), noteFocus(notes, clip, delta, 0, 0, true)});
}

void NoteActions::editNotesLength(const QList<Note *> &notes, const int delta, SingingClip *clip,
                                  Track *track) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Edit note length"));
    addClipExtensionToFit(extendedNoteEnd(notes, *clip, delta), clip, track);
    addAction(new EditNotesLengthAction(notes, delta, clip));
    setFocusTransition({noteFocus(notes, clip), noteFocus(notes, clip, 0, 0, delta)});
}

void NoteActions::editNotePosition(const QList<Note *> &notes, const int deltaTick,
                                   const int deltaKey, SingingClip *clip, Track *track) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Edit note position"));
    addClipExtensionToFit(extendedNoteEnd(notes, *clip, deltaTick), clip, track);
    addAction(new EditNotePositionAction(notes, deltaTick, deltaKey, clip));
    setFocusTransition({noteFocus(notes, clip), noteFocus(notes, clip, deltaTick, deltaKey)});
}

void NoteActions::editNotesWordProperties(const QList<Note *> &notes,
                                          const QList<Note::WordProperties> &args,
                                          SingingClip *clip,
                                          const QList<WordPropertyEditOptions> &options) {
    setTranslatableName("NoteActions",
                        QT_TRANSLATE_NOOP("NoteActions", "Edit note word properties"));
    addAction(new EditNoteWordPropertiesAction(notes, args, clip, options));
    const auto focus = noteFocus(notes, clip);
    setFocusTransition({focus, focus});
}


void NoteActions::editNotePhonemeOffset(Note *note, const QList<int> &offsets, SingingClip *clip) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Edite phoneme offset"));
    addAction(new EditPhonemeOffsetAction(note, offsets, clip));
    const auto focus = noteFocus({note}, clip);
    setFocusTransition({focus, focus});
}

void NoteActions::resetPhonemeOffsets(const QList<Note *> &notes, SingingClip *clip) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Reset phoneme offsets"));
    addAction(new ResetPhonemeOffsetsAction(notes, clip));
    const auto focus = noteFocus(notes, clip);
    setFocusTransition({focus, focus});
}

void NoteActions::splitNote(Note *originalNote, std::unique_ptr<Note> newNote, int newLength,
                            SingingClip *clip) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Split note"));
    const auto before = noteFocus({originalNote}, clip);
    auto after = noteFocus({originalNote}, clip);
    after.tickEnd = after.tickStart + newLength;
    const auto newNoteFocus = noteFocus({newNote.get()}, clip);
    addAction(new SplitNoteAction(originalNote, std::move(newNote), newLength, clip));
    after.objectIds.append(newNoteFocus.objectIds);
    after.tickStart = qMin(after.tickStart, newNoteFocus.tickStart);
    after.tickEnd = qMax(after.tickEnd, newNoteFocus.tickEnd);
    after.valueStart = qMin(after.valueStart, newNoteFocus.valueStart);
    after.valueEnd = qMax(after.valueEnd, newNoteFocus.valueEnd);
    setFocusTransition({before, after});
}

void NoteActions::quantizeNotes(const QList<Note *> &notes,
                                const QList<QPair<int, int>> &newStartLengths, SingingClip *clip,
                                Track *track) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Quantize notes"));
    addGeometryChanges(notes, newStartLengths, clip, track);
}

void NoteActions::editNotesGeometry(const QList<Note *> &notes,
                                    const QList<QPair<int, int>> &newStartLengths,
                                    SingingClip *clip, Track *track) {
    setTranslatableName("NoteActions", QT_TRANSLATE_NOOP("NoteActions", "Resize notes"));
    addGeometryChanges(notes, newStartLengths, clip, track);
}

void NoteActions::addGeometryChanges(const QList<Note *> &notes,
                                     const QList<QPair<int, int>> &newStartLengths,
                                     SingingClip *clip, Track *track) {
    QList<QuantizeNotesAction::Change> changes;
    changes.reserve(notes.size());
    int contentEnd = 0;
    for (int i = 0; i < notes.size(); ++i) {
        const auto note = notes.at(i);
        if (!note)
            continue;
        QuantizeNotesAction::Change change;
        change.note = note;
        change.oldStart = note->localStart();
        change.oldLength = note->length();
        change.newStart = newStartLengths.at(i).first;
        change.newLength = newStartLengths.at(i).second;
        changes.append(change);
        const int newEnd = change.newStart + change.newLength;
        if (newEnd > change.oldStart + change.oldLength && visibleInClip(*note, *clip))
            contentEnd = std::max(contentEnd, newEnd);
    }
    addClipExtensionToFit(contentEnd, clip, track);

    const auto before = noteFocus(notes, clip);
    auto after = before;
    after.tickStart = std::numeric_limits<double>::max();
    after.tickEnd = std::numeric_limits<double>::lowest();
    for (const auto &change : changes) {
        after.tickStart = qMin(after.tickStart, static_cast<double>(change.newStart));
        after.tickEnd =
            qMax(after.tickEnd, static_cast<double>(change.newStart + change.newLength));
    }
    if (changes.isEmpty())
        after.tickStart = after.tickEnd = 0;
    addAction(new QuantizeNotesAction(std::move(changes), clip));
    setFocusTransition({before, after});
}
