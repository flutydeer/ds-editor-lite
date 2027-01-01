#include "OKCancelDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include <QQuickItem>

OKCancelDialog::OKCancelDialog(WindowDialogs::Owner parent, Frame frame)
    : QuickFormDialog(parent, frame) {
    refreshCommands();
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this,
            &OKCancelDialog::refreshCommands);
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int id) {
        if (id == Accepted)
            accept();
        else if (id == Rejected)
            reject();
    });
}

void OKCancelDialog::setOkEnabled(bool enabled) {
    if (m_okEnabled != enabled) {
        m_okEnabled = enabled;
        refreshCommands();
    }
}

void OKCancelDialog::setCancelEnabled(bool enabled) {
    if (m_cancelEnabled != enabled) {
        m_cancelEnabled = enabled;
        refreshCommands();
    }
}

void OKCancelDialog::accept() {
    if (m_okEnabled)
        QuickFormDialog::accept();
}

void OKCancelDialog::fitToForm() {
    if (!sceneReady() || !formItem())
        return;
    const auto *form = formItem();
    const int width = minimumWidth();
    rootObject()->setWidth(width);
    const int height = qCeil(form->implicitHeight()) + chromeHeight();
    resize(width, height);
    rootObject()->setSize(size());
}

void OKCancelDialog::refreshCommands() {
    setCommands({{Accepted, tr("&OK"), DialogCommand::AcceptRole, true, m_okEnabled},
                 {Rejected, tr("&Cancel"), DialogCommand::RejectRole, false, m_cancelEnabled}});
}
