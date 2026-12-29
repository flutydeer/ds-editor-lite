#include "SplitNoteAction.h"

#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

SplitNoteAction::SplitNoteAction(Note *originalNote, std::unique_ptr<Note> newNote, int newLength,
                                 SingingClip *clip)
    : m_originalNote(originalNote), m_newNote(newNote.get()), m_detached(std::move(newNote)),
      m_originalLength(originalNote->length()), m_newLength(newLength), m_clip(clip) {
}

SplitNoteAction::~SplitNoteAction() = default;

void SplitNoteAction::execute() {
    const auto previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(*m_clip);
    m_clip->removeNote(m_originalNote);
    m_originalNote->setLength(m_newLength);
    m_clip->insertNote(m_originalNote);

    m_clip->insertNote(m_detached.release());
    m_resetRecords =
        SingingClipPhonemeNormalizer::normalizeEditedOffsets(*m_clip, previousWordStates);
    m_clip->notifyNoteChanged(SingingClip::TimeKeyPropertyChange, QList<Note *>{m_originalNote});
    m_clip->notifyNoteChanged(SingingClip::Insert, QList<Note *>{m_newNote});
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}

void SplitNoteAction::undo() {
    m_clip->removeNote(m_newNote);
    m_detached.reset(m_newNote);

    m_clip->removeNote(m_originalNote);
    m_originalNote->setLength(m_originalLength);
    m_clip->insertNote(m_originalNote);

    SingingClipPhonemeNormalizer::restoreEditedOffsets(m_resetRecords);
    m_clip->notifyNoteChanged(SingingClip::Remove, QList<Note *>{m_newNote});
    m_clip->notifyNoteChanged(SingingClip::TimeKeyPropertyChange, QList<Note *>{m_originalNote});
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}
