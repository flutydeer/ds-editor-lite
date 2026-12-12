#include "DocumentRecoveryDialog.h"

#include "UI/Dialogs/Base/MessageDialog.h"

#include <QDateTime>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QStandardItemModel>

#include <algorithm>

namespace {
    enum Action { Later, Recover, DeleteBackups };

    QString displayName(const AutoRecover::RecoveryCandidate &candidate) {
        const auto &metadata = candidate.metadata;
        if (!metadata.projectName.isEmpty())
            return metadata.projectName;
        const auto baseName = QFileInfo(metadata.originalPath).completeBaseName();
        if (!baseName.isEmpty())
            return baseName;
        return DocumentRecoveryDialog::tr("Untitled project");
    }

    QString backupTime(const QDateTime &written) {
        const auto age = qMax<qint64>(0, written.secsTo(QDateTime::currentDateTime()));
        const auto clock = written.toString(QStringLiteral("HH:mm"));
        if (age < 60)
            return DocumentRecoveryDialog::tr("%1 (just now)").arg(clock);
        if (age < 3600)
            return DocumentRecoveryDialog::tr("%1 (%2 min ago)").arg(clock).arg(age / 60);
        if (age < 86400)
            return DocumentRecoveryDialog::tr("%1 (%2 h ago)").arg(clock).arg(age / 3600);
        return written.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    }
}

DocumentRecoveryDialog::DocumentRecoveryDialog(QList<AutoRecover::RecoveryCandidate> candidates,
                                               WindowDialogs::Owner owner)
    : QuickFormDialog(owner), m_candidates(std::move(candidates)),
      m_projects(new QStandardItemModel(this)) {
    setTitle(tr("Document Recovery"));
    setHeading(tr("Found %1 unsaved document(s)").arg(m_candidates.size()));
    auto message = tr("These documents were not closed normally. You can restore them from the "
                      "last automatic backup.");
    message += u' ';
    message += tr("Backups you keep here are offered again the next time the application starts.");
    const bool hasModifiedFile =
        std::any_of(m_candidates.cbegin(), m_candidates.cend(), [](const auto &candidate) {
            return candidate.state == AutoRecover::CandidateState::FileModified;
        });
    if (hasModifiedFile) {
        message += u' ';
        message += tr("Entries whose file was modified after the backup are restored without that "
                      "file, so saving asks for a new location.");
    }
    setDescription(message);
    setMinimumSize({720, 400});
    setModality(Qt::WindowModal);
    m_projects->setHorizontalHeaderLabels({tr("Project"), tr("Location"), tr("Backup")});
    m_projects->setItemRoleNames({{Qt::DisplayRole, "display"}, {Qt::CheckStateRole, "checked"}});
    for (const auto &candidate : m_candidates)
        addRow(candidate);

    setFormSource(QUrl(QStringLiteral("qrc:/ui/RecoveryTable.qml")),
                  {{"dialog", QVariant::fromValue(this)},
                   {"projects", QVariant::fromValue(m_projects)},
                   {"controlFont", QGuiApplication::font()}});
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int id) {
        switch (id) {
            case Recover:
                accept();
                break;
            case DeleteBackups:
                onDeleteClicked();
                break;
            case Later:
                reject();
                break;
        }
    });
    updateCommands();
    resizeToFormHint();
}

DocumentRecoveryDialog::~DocumentRecoveryDialog() {
    setFormSource({});
}

void DocumentRecoveryDialog::addRow(const AutoRecover::RecoveryCandidate &candidate) {
    auto *item = new QStandardItem(displayName(candidate));
    // A changed file can only be restored as a separate document with explicit consent.
    const bool modified = candidate.state == AutoRecover::CandidateState::FileModified;
    item->setCheckState(modified ? Qt::Unchecked : Qt::Checked);
    if (!modified)
        ++m_selectedCount;
    auto location = candidate.restorePath;
    if (location.isEmpty())
        location = modified ? tr("The file changed after this backup") : tr("Not saved to a file");
    m_projects->appendRow({item, new QStandardItem(location),
                           new QStandardItem(backupTime(candidate.metadata.writtenAt))});
}

QList<qreal> DocumentRecoveryDialog::columnTextWidths(const QFont &font) const {
    const QFontMetricsF metrics(font);
    QList<qreal> widths(m_projects->columnCount(), 0);
    // Location fills the space left by the two content-sized columns.
    for (int row = 0; row < m_projects->rowCount(); ++row) {
        for (const int column : {0, 2}) {
            const auto *item = m_projects->item(row, column);
            widths[column] = qMax(widths[column], metrics.horizontalAdvance(item->text()));
        }
    }
    return widths;
}

void DocumentRecoveryDialog::toggleProject(int row) {
    if (auto *item = m_projects->item(row)) {
        const bool checked = item->checkState() == Qt::Checked;
        const bool hadSelection = m_selectedCount > 0;
        m_selectedCount += checked ? -1 : 1;
        item->setCheckState(checked ? Qt::Unchecked : Qt::Checked);
        if (hadSelection != (m_selectedCount > 0))
            updateCommands();
    }
}

QList<AutoRecover::RecoveryCandidate> DocumentRecoveryDialog::selectedCandidates() const {
    QList<AutoRecover::RecoveryCandidate> result;
    for (int i = 0; i < m_projects->rowCount(); ++i) {
        if (m_projects->item(i)->checkState() == Qt::Checked)
            result.append(m_candidates.at(i));
    }
    return result;
}

bool DocumentRecoveryDialog::deleteRequested() const {
    return m_deleteRequested;
}

const QList<AutoRecover::RecoveryCandidate> &DocumentRecoveryDialog::candidates() const {
    return m_candidates;
}

void DocumentRecoveryDialog::onDeleteClicked() {
    MessageDialog::confirmDestructive(
        *this, tr("Delete automatic backups"),
        tr("Delete %1 automatic backup(s)? Their unsaved content will be lost.")
            .arg(m_candidates.size()),
        tr("Delete"), [this] {
            m_deleteRequested = true;
            accept();
        });
}

void DocumentRecoveryDialog::updateCommands() {
    setCommands({{Recover, tr("Recover"), QDialogButtonBox::AcceptRole, true,
                  m_selectedCount > 0},
                 {Later, tr("Remind Me Later"), QDialogButtonBox::RejectRole},
                 {DeleteBackups, tr("Ignore and Delete"), QDialogButtonBox::DestructiveRole}});
}
