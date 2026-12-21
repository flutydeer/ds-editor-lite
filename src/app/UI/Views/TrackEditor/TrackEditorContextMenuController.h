#ifndef TRACKEDITORCONTEXTMENUCONTROLLER_H
#define TRACKEDITORCONTEXTMENUCONTROLLER_H

#include <lite/ProjectModel/AppModel/AudioInfoModel.h>
#include <lite/ProjectModel/AppModel/Clip.h>

#include <QObject>
#include <QPoint>
#include <QVector>

class QQuickItem;
class TrackEditorView;

struct TrackEditorMenuContext {
    enum class Target { Background, SingingClip, AudioClip };

    Target target = Target::Background;
    QPoint globalPos;
    int rawTick = 0;
    int snappedTick = 0;
    int trackIndex = -1;
    int clipId = -1;
    QList<int> selectedClipIds;
    bool audioMissing = false;
};

struct TrackPastePreviewNote {
    int start = 0;
    int length = 0;
    int key = 0;
};

struct TrackPastePreviewClip {
    IClip::ClipType type = IClip::Generic;
    Clip::ClipCommonProperties properties;
    int trackIndexOffset = 0;
    QVector<TrackPastePreviewNote> notes;
    QString audioPath;
    AudioInfoModel audioInfo;
};

struct TrackPastePreviewData {
    QVector<TrackPastePreviewClip> clips;
};

// Where the "Split Clip" hover preview draws the cut line
struct TrackSplitPreviewData {
    int trackIndex = -1;
    int splitTick = 0;
};

class ITrackEditorPreviewHost {
public:
    virtual ~ITrackEditorPreviewHost() = default;
    virtual void showTrackPastePreview(const TrackPastePreviewData &data, int previewTick,
                                       int baseTrackIndex) = 0;
    virtual void clearTrackPastePreview() = 0;
    // `splitTick` is absolute and already snapped by the caller
    virtual void showTrackSplitPreview(const TrackSplitPreviewData &data) = 0;
    virtual void clearTrackSplitPreview() = 0;
};

class TrackEditorContextMenuController final : public QObject {
    Q_OBJECT
public:
    explicit TrackEditorContextMenuController(TrackEditorView *owner);

    void showMenu(const TrackEditorMenuContext &context, QQuickItem *menuAnchor,
                  ITrackEditorPreviewHost *previewHost);
    void cutSelection() const;
    void copySelection() const;
    void pasteSelection() const;
    void deleteSelection(const QList<int> &clipIds = {}) const;
    void selectAll() const;

private:
    void insertAudioClip(int trackIndex, int tick) const;
    void relocateAudioClip(int clipId) const;
    void showClipProperties(int clipId, QQuickItem *anchor) const;
    // WYSIWYG grid step from the owning TrackEditorView; 1 (no snap) when
    // the view is unavailable.
    [[nodiscard]] int gridStepAt(int tick) const;

    TrackEditorView *const m_owner;
};

#endif // TRACKEDITORCONTEXTMENUCONTROLLER_H
