#ifndef BATCHIMPORTACTIONS_H
#define BATCHIMPORTACTIONS_H

#include <lite/History/ActionSequence.h>
#include <lite/MusicBase/Tempo.h>
#include <lite/MusicBase/TimeSignature.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QList>

#include <memory>
#include <vector>

class AppModel;

// One undoable history item that commits a whole prepared import batch:
// optional tempo/time-signature changes first, then per-item clip insertion
// into existing tracks or into tracks created on the fly.
class BatchImportActions final : public ActionSequence {
public:
    // A new track already owns its clips. Only an insert into an existing
    // track stages a separate clip here.
    struct Item {
        std::unique_ptr<Clip> clip;
        Track *existingTrack = nullptr;
        std::unique_ptr<Track> newTrack;
    };

    static BatchImportActions *build(const QList<Tempo> &oldTempos, const QList<Tempo> &newTempos,
                                     const QList<TimeSignature> &oldSignatures,
                                     const QList<TimeSignature> &newSignatures,
                                     std::vector<Item> items, AppModel *model);
};

#endif // BATCHIMPORTACTIONS_H
