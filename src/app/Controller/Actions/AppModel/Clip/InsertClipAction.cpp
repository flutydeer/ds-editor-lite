#include "InsertClipAction.h"

#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Clip.h>

InsertClipAction *InsertClipAction::build(std::unique_ptr<Clip> clip, Track *track) {
    const auto a = new InsertClipAction;
    a->m_clip = clip.get();
    a->m_detached = std::move(clip);
    a->m_track = track;
    return a;
}

InsertClipAction::~InsertClipAction() = default;

void InsertClipAction::execute() {
    m_track->insertClip(m_detached.release());
    m_track->notifyClipChanged(Track::Inserted, m_clip);
}

void InsertClipAction::undo() {
    m_track->removeClip(m_clip);
    m_detached.reset(m_clip);
    m_track->notifyClipChanged(Track::Removed, m_clip);
}
