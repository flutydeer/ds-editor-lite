#ifndef PIANOROLLGRAPHICSVIEWHELPER_H
#define PIANOROLLGRAPHICSVIEWHELPER_H

#include <lite/ProjectModel/SingingClipSlicer/Models/SliceResult.h>

#include <QList>
#include <QRectF>
#include <QString>

class DrawCurve;
class Note;
class SingingClip;

namespace PianoRollGraphicsViewHelper {
    // Snapped and validated position of a note split, in clip-local ticks
    struct SplitPreviewPosition {
        bool valid = false;
        int localSplitPos = 0;
    };

    QString defaultLyricForNewNote(const SingingClip *clip);
    [[nodiscard]] bool drawNote(int rStart, int length, int keyIndex);
    [[nodiscard]] bool splitNote(int noteId, int tick);
    // Snaps `globalTick` the same way splitNote() does and validates that it
    // falls strictly inside the note
    [[nodiscard]] SplitPreviewPosition splitPreviewPosition(const SingingClip *clip,
                                                            const Note *note, int globalTick);
    void editPitch(const QList<DrawCurve *> &curves);

    // Size of the inference-error badge drawn on silenced notes, in logical pixels
    [[nodiscard]] QSizeF noteErrorBadgeSize();
    // The inference-error badge rect inside a note rect, in the same coordinate
    // system and units as the given note rect
    [[nodiscard]] QRectF noteErrorBadgeRect(const QRectF &noteRect);
    // Short category label for a note excluded from inference, for tooltip titles
    [[nodiscard]] QString noteInferenceErrorTitle(NoteInferenceIssueReason reason);
    // Human-readable one-line explanation for a note excluded from inference,
    // for tooltip bodies when the task reports no more specific detail
    [[nodiscard]] QString noteInferenceErrorText(const NoteInferenceErrorInfo &error);
    // Localized display name of a conversion language id
    [[nodiscard]] QString languageDisplayName(const QString &language);
}

#endif // PIANOROLLGRAPHICSVIEWHELPER_H
