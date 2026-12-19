#pragma once

#include "UI/Dialogs/Base/OKCancelDialog.h"
#include "UI/Views/Common/TimelineMarkerEditor.h"

class TimelineMarkerDialog : public OKCancelDialog {
    Q_OBJECT
public:
    void accept() override;
    Q_INVOKABLE void confirmInput() { OKCancelDialog::accept(); }

signals:
    void submitRequested();

protected:
    TimelineMarkerDialog(TimelineMarkerEditor::Kind kind, const QString &title,
                         const QString &description, WindowDialogs::Owner parent,
                         std::function<qint64()> now = {});

    TimelineMarkerEditor *const m_editor;

    void showEvent(QShowEvent *event) override;

private:
    void growToFormWidth();
};
