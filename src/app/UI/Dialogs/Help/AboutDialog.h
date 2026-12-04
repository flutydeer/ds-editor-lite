#ifndef ABOUTDIALOG_H
#define ABOUTDIALOG_H

#include "UI/Dialogs/Base/Dialog.h"

// The "About" box: product identity, build metadata (from <lite/BuildInfo.h>)
// and license. Built on the shared Dialog base (frameless + theme-aware).
class AboutDialog final : public Dialog {
    Q_OBJECT

public:
    explicit AboutDialog(WindowDialogs::Owner parent = nullptr);

private:
    [[nodiscard]] QString buildHtml() const;
};

#endif // ABOUTDIALOG_H
