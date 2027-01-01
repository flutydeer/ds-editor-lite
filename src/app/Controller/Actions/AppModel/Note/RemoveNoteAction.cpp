#include "RemoveNoteAction.h"

#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

RemoveNoteAction::RemoveNoteAction(const QList<Note *> &notes, SingingClip *clip)
    : m_notes(notes), m_clip(clip) {
    m_detached.reserve(static_cast<size_t>(notes.size()));
}

RemoveNoteAction::~RemoveNoteAction() = default;

void RemoveNoteAction::execute() {
    const auto previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(*m_clip);
    for (auto *note : m_notes) {
        m_clip->removeNote(note);
        m_detached.emplace_back(note);
    }
    m_resetRecords =
        SingingClipPhonemeNormalizer::normalizeEditedOffsets(*m_clip, previousWordStates);
    m_clip->notifyNoteChanged(SingingClip::Remove, m_notes);
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}

void RemoveNoteAction::undo() {
    for (auto &note : m_detached)
        m_clip->insertNote(note.release());
    m_detached.clear();
    SingingClipPhonemeNormalizer::restoreEditedOffsets(m_resetRecords);
    m_clip->notifyNoteChanged(SingingClip::Insert, m_notes);
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}
