#ifndef EDITTEMPODIALOG_H
#define EDITTEMPODIALOG_H

#include "TimelineMarkerDialog.h"

// Modal editor for one tempo-map point. The caller commits only on accept, so
// an insert or edit is represented by exactly one undoable history entry.
class EditTempoDialog final : public TimelineMarkerDialog {
    Q_OBJECT

public:
    explicit EditTempoDialog(int tick, double tempo, WindowDialogs::Owner parent = {},
                             std::function<qint64()> now = {});

    [[nodiscard]] double tempo() const;
};

#endif // EDITTEMPODIALOG_H
