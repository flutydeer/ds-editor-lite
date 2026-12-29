#ifndef REMOVECLIPACTION_H
#define REMOVECLIPACTION_H

#include <lite/History/IAction.h>

#include <memory>

class Track;
class Clip;

class RemoveClipAction final : public IAction {
public:
    static RemoveClipAction *build(Clip *clip, Track *track);
    ~RemoveClipAction() override;
    void execute() override;
    void undo() override;

private:
    Clip *m_clip = nullptr;
    std::unique_ptr<Clip> m_detached;
    Track *m_track = nullptr;
};



#endif // REMOVECLIPACTION_H
