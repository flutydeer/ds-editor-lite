#ifndef ABOUTDIALOG_H
#define ABOUTDIALOG_H

#include "UI/Dialogs/Base/QuickDialogWindow.h"

// The "About" box: product identity, build metadata (from <lite/BuildInfo.h>)
// and license.
class AboutDialog final : public QuickDialogWindow {
    Q_OBJECT

public:
    explicit AboutDialog(WindowDialogs::Owner parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void fitContent();
    [[nodiscard]] QString buildHtml() const;
};

#endif // ABOUTDIALOG_H
