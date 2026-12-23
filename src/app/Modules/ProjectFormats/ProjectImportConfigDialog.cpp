#include "ProjectImportConfigDialog.h"

#include "Modules/ProjectConverters/MidiConfigPage.h"

#include <QQuickItem>

namespace {
    constexpr QMargins importFormMargins(0, 12, 0, 0);
}

ProjectImportConfigDialog::ProjectImportConfigDialog(WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::Project, parent) {
}

ProjectImportConfigDialog::ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent)
    : QuickFormDialog(parent), m_variant(variant) {
    setProjectModal();
    setFormMargins(importFormMargins);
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
    auto *midiPage = qobject_cast<MidiConfigPage *>(page);
    m_singleFileImport = m_variant == Variant::Project;
    QUrl formSource;
    if (m_variant == Variant::BatchMidi)
        formSource = QUrl(QStringLiteral("qrc:/ui/MidiBatchImportForm.qml"));
    else if (midiPage)
        formSource = QUrl(QStringLiteral("qrc:/ui/MidiImportForm.qml"));
    else
        formSource = QUrl(QStringLiteral("qrc:/ui/DspxImportForm.qml"));
    auto *form = setFormSource(formSource, {{"dialog", QVariant::fromValue(this)},
                                            {"controller", QVariant::fromValue(page)}});
    if (m_singleFileImport) {
        connect(page, &ProjectImportConfigPage::selectedTracksChanged, this,
                &ProjectImportConfigDialog::syncImportCommands);
        connect(page, &ProjectImportConfigPage::busyChanged, this,
                &ProjectImportConfigDialog::syncImportCommands);
        connect(form, &QQuickItem::implicitHeightChanged, this,
                [this] { syncWindowHeight(); });
        syncImportCommands();
    } else {
        setCommands({{Accepted, tr("OK"), DialogCommand::AcceptRole, true},
                     {Rejected, tr("Cancel"), DialogCommand::RejectRole}});
    }
    const auto [formWidth, formHeight] = contentMinimum();
    const int sideMargins = importFormMargins.left() + importFormMargins.right();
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

void ProjectImportConfigDialog::syncImportCommands() {
    if (!m_singleFileImport || !m_page)
        return;
    const bool busy = m_page->busy();
    const int selectedCount = m_page->selectedTrackCount();
    QString text;
    if (busy)
        text = tr("Re-parsing...");
    else if (selectedCount > 0)
        text = tr("Import %n track(s)", nullptr, selectedCount);
    else
        text = tr("Import");
    setCommands({{Accepted, text, DialogCommand::AcceptRole, true, !busy && selectedCount > 0},
                 {Rejected, tr("Cancel"), DialogCommand::RejectRole}});
}

void ProjectImportConfigDialog::syncWindowHeight() {
    if (!m_singleFileImport || !formItem())
        return;
    const int requiredHeight = contentMinimum().height() + chromeHeight(width());
    setMinimumHeight(requiredHeight);
    if (isVisible() && height() < requiredHeight)
        resize(width(), requiredHeight);
}
