#pragma once

#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <QSet>
#include <algorithm>

// Inference refreshes the original word data without replacing manual edits.
inline void rejectOnNoteEdit(QuickFormDialog *dialog, SingingClip *clip, const QList<int> &ids) {
    QObject::connect(clip, &SingingClip::noteChanged, dialog,
                     [dialog, targets = QSet<int>(ids.cbegin(), ids.cend())](
                         SingingClip::NoteChangeType change, const QList<Note *> &notes) {
        if (!dialog->isVisible() || change == SingingClip::Insert ||
            change == SingingClip::OriginalWordPropertyChange)
            return;
        if (std::ranges::any_of(notes, [&](const Note *note) { return targets.contains(note->id()); }))
            dialog->reject();
    });
}
