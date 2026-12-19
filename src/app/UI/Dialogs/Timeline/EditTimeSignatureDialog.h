#ifndef EDITTIMESIGNATUREDIALOG_H
#define EDITTIMESIGNATUREDIALOG_H

#include "TimelineMarkerDialog.h"

// Modal editor for one time signature point. The caller applies the values
// only when the dialog is accepted, so each confirmed edit is exactly one
// undoable operation.
class EditTimeSignatureDialog final : public TimelineMarkerDialog {
    Q_OBJECT

public:
    explicit EditTimeSignatureDialog(int barIndex, int numerator, int denominator,
                                     WindowDialogs::Owner parent = nullptr);

    [[nodiscard]] int numerator() const;
    [[nodiscard]] int denominator() const;
};

#endif // EDITTIMESIGNATUREDIALOG_H
