#ifndef INSERTNOTEACTION_H
#define INSERTNOTEACTION_H

#include <lite/History/IAction.h>
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"

#include <QList>

class SingingClip;
class Note;

class InsertNoteAction final : public IAction {
public:
    explicit InsertNoteAction(const QList<Note *> &notes, SingingClip *clip,
                              const QSet<Note *> &suppliedTimings = {})
        : m_notes(notes), m_suppliedTimings(suppliedTimings), m_clip(clip) {};
    void execute() override;
    void undo() override;

private:
    QList<Note *> m_notes;
    QSet<Note *> m_suppliedTimings;
    QList<SingingClipPhonemeNormalizer::ResetRecord> m_resetRecords;
    SingingClip *m_clip = nullptr;
};



#endif // INSERTNOTEACTION_H
