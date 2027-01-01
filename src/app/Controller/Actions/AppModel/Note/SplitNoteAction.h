#ifndef SPLITNOTEACTION_H
#define SPLITNOTEACTION_H

#include <lite/History/IAction.h>
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"

#include <QList>

#include <memory>

class SingingClip;
class Note;

class SplitNoteAction final : public IAction {
public:
    explicit SplitNoteAction(Note *originalNote, std::unique_ptr<Note> newNote, int newLength,
                             SingingClip *clip);
    ~SplitNoteAction() override;
    void execute() override;
    void undo() override;

private:
    Note *m_originalNote = nullptr;
    Note *m_newNote = nullptr;
    std::unique_ptr<Note> m_detached;
    QList<SingingClipPhonemeNormalizer::ResetRecord> m_resetRecords;
    int m_originalLength = 0;
    int m_newLength = 0;
    SingingClip *m_clip = nullptr;
};

#endif // SPLITNOTEACTION_H
