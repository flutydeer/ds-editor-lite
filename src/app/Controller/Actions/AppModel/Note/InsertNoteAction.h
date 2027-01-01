#ifndef INSERTNOTEACTION_H
#define INSERTNOTEACTION_H

#include <lite/History/IAction.h>
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"

#include <QList>

#include <memory>
#include <vector>

class SingingClip;
class Note;

class InsertNoteAction final : public IAction {
public:
    explicit InsertNoteAction(std::vector<std::unique_ptr<Note>> notes, SingingClip *clip,
                              const QSet<Note *> &suppliedTimings = {});
    ~InsertNoteAction() override;
    void execute() override;
    void undo() override;

private:
    QList<Note *> m_notes;
    std::vector<std::unique_ptr<Note>> m_detached;
    QSet<Note *> m_suppliedTimings;
    QList<SingingClipPhonemeNormalizer::ResetRecord> m_resetRecords;
    SingingClip *m_clip = nullptr;
};



#endif // INSERTNOTEACTION_H
