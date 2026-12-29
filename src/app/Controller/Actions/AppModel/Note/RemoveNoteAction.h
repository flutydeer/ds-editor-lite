#ifndef REMOVENOTEACTION_H
#define REMOVENOTEACTION_H

#include <lite/History/IAction.h>
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"

#include <QList>

#include <memory>
#include <vector>

class SingingClip;
class Note;

class RemoveNoteAction final : public IAction {
public:
    explicit RemoveNoteAction(const QList<Note *> &notes, SingingClip *clip);
    ~RemoveNoteAction() override;
    void execute() override;
    void undo() override;

private:
    QList<Note *> m_notes;
    std::vector<std::unique_ptr<Note>> m_detached;
    QList<SingingClipPhonemeNormalizer::ResetRecord> m_resetRecords;
    SingingClip *m_clip = nullptr;
};



#endif // REMOVENOTEACTION_H
