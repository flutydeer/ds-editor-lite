#include "ProjectImportConfigDialog.h"

#include "Modules/ProjectConverters/MidiConfigPage.h"

#include <QQuickItem>
#include <QtMath>

namespace {
    constexpr QMargins formMargins(21, 21, 21, 9);
}

ProjectImportConfigDialog::ProjectImportConfigDialog(WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::Project, parent) {
}

ProjectImportConfigDialog::ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent)
    : QuickFormDialog(parent), m_variant(variant) {
    setProjectModal();
    setFormMargins(formMargins);
    setMinimumWidth(320);

    setCommands({{Accepted, tr("OK"), DialogCommand::AcceptRole, true},
                 {Rejected, tr("Cancel"), DialogCommand::RejectRole}});
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int command) {
        if (command == Accepted)
            accept();
        else
            reject();
    });
}

ProjectImportConfigDialog::~ProjectImportConfigDialog() {
    setFormSource({});
}

void ProjectImportConfigDialog::setPage(ProjectImportConfigPage *page, const QSize &requestedSize) {
    if (m_page == page)
        return;
    const bool firstPage = !m_page;
    if (!firstPage) {
        setFormSource({});
        delete m_page;
    }
    m_page = page;
    if (!page)
        return;
    page->setParent(this);
    setFormSource(QUrl(QStringLiteral("qrc:/ui/ProjectImportForm.qml")),
                  {{"dialog", QVariant::fromValue(this)},
                   {"controller", QVariant::fromValue(page)},
                   {"midi", qobject_cast<MidiConfigPage *>(page) != nullptr},
                   {"batch", m_variant == Variant::BatchMidi}});
    const auto [formWidth, formHeight] = contentMinimum();
    const int sideMargins = formMargins.left() + formMargins.right();
    const int chrome = chromeHeight();
    setMinimumSize({qMax(320, formWidth + sideMargins), formHeight + chrome});
    if (firstPage) {
        if (requestedSize.isValid()) {
            resize(requestedSize.expandedTo(minimumSize()));
            return;
        }
        resizeToFormHint();
    }
}

ProjectImportConfigPage *ProjectImportConfigDialog::page() const {
    return m_page;
}
