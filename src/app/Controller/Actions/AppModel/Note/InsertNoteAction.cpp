#include "InsertNoteAction.h"


#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Note.h>

InsertNoteAction::InsertNoteAction(std::vector<std::unique_ptr<Note>> notes, SingingClip *clip,
                                   const QSet<Note *> &suppliedTimings)
    : m_detached(std::move(notes)), m_suppliedTimings(suppliedTimings), m_clip(clip) {
    m_notes.reserve(static_cast<qsizetype>(m_detached.size()));
    for (const auto &note : m_detached)
        m_notes.append(note.get());
}

InsertNoteAction::~InsertNoteAction() = default;

void InsertNoteAction::execute() {
    const auto previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(*m_clip);
    for (auto &note : m_detached)
        m_clip->insertNote(note.release());
    m_detached.clear();
    m_resetRecords =
        SingingClipPhonemeNormalizer::normalizeEditedOffsets(*m_clip, previousWordStates,
                                                              m_suppliedTimings);
    m_clip->notifyNoteChanged(SingingClip::Insert, m_notes);
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}

void InsertNoteAction::undo() {
    for (auto *note : m_notes) {
        m_clip->removeNote(note);
        m_detached.emplace_back(note);
    }
    SingingClipPhonemeNormalizer::restoreEditedOffsets(m_resetRecords);
    m_clip->notifyNoteChanged(SingingClip::Remove, m_notes);
    if (!m_resetRecords.isEmpty())
        m_clip->notifyNoteChanged(
            SingingClip::EditedPhonemeOffsetChange,
            SingingClipPhonemeNormalizer::notesFromResetRecords(m_resetRecords));
}
