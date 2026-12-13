#ifndef GHOSTNOTELAYER_H
#define GHOSTNOTELAYER_H

#include <QVector>

#include <limits>

#include "GhostNoteSource.h"
#include "UI/Views/Common/EditorRhiGeometry.h"

// Cached in scene coordinates so the camera can move inside the retained range
// without changing the geometry or uploading the bars again.
class GhostNoteLayer final {
public:
    // Both the note list and the theme affect the cached bars.
    void markDirty();
    [[nodiscard]] quint64 generation() const { return m_generation; }

    // The geometry must match the renderer. Scene x of a local tick is
    // tick * pixelsPerTick + xAtZeroTick, scene y of a key row is
    // (127 - keyIndex) * rowHeight, and [localStart, localEnd] x [sceneTop, sceneBottom]
    // is the range the current frame must cover.
    [[nodiscard]] const QVector<EditorRhiBar> &
        ensureUpToDate(const GhostNoteSource *source, double clipStart, double xAtZeroTick,
                       double pixelsPerTick, double rowHeight, double dpr, double localStart,
                       double localEnd, double sceneTop, double sceneBottom);

private:
    void rebuild(const GhostNoteSource *source, double clipStart, double xAtZeroTick,
                 double pixelsPerTick, double rowHeight, double dpr, double localStart,
                 double localEnd, double sceneTop, double sceneBottom);

    QVector<EditorRhiBar> m_bars;
    bool m_dirty = true;
    quint64 m_generation = 0;
    // Parameters the retained geometry was built with; any mismatch triggers a rebuild.
    // The coverage window starts empty, so the first frame always emits.
    bool m_enabled = false;
    double m_dpr = 0.0;
    double m_pixelsPerTick = 0.0;
    double m_rowHeight = 0.0;
    double m_clipStart = 0.0;
    double m_xAtZeroTick = 0.0;
    double m_fromTick = std::numeric_limits<double>::infinity();
    double m_toTick = -std::numeric_limits<double>::infinity();
    double m_bandTop = std::numeric_limits<double>::infinity();
    double m_bandBottom = -std::numeric_limits<double>::infinity();
};

#endif // GHOSTNOTELAYER_H
