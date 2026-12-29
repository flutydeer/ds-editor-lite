#ifndef INSERTCLIPACTION_H
#define INSERTCLIPACTION_H

#include <lite/History/IAction.h>

#include <memory>

class Track;
class Clip;

class InsertClipAction final : public IAction {
public:
    static InsertClipAction *build(std::unique_ptr<Clip> clip, Track *track);
    ~InsertClipAction() override;
    void execute() override;
    void undo() override;

private:
    Clip *m_clip = nullptr;
    std::unique_ptr<Clip> m_detached;
    Track *m_track = nullptr;
};



#endif // INSERTCLIPACTION_H
