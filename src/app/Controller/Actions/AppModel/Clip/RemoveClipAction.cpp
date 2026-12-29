#include "RemoveClipAction.h"

#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Clip.h>

RemoveClipAction *RemoveClipAction::build(Clip *clip, Track *track) {
    const auto a = new RemoveClipAction;
    a->m_clip = clip;
    a->m_track = track;
    return a;
}

RemoveClipAction::~RemoveClipAction() = default;

void RemoveClipAction::execute() {
    m_track->removeClip(m_clip);
    m_detached.reset(m_clip);
    m_track->notifyClipChanged(Track::Removed, m_clip);
}

void RemoveClipAction::undo() {
    m_track->insertClip(m_detached.release());
    m_track->notifyClipChanged(Track::Inserted, m_clip);
}
