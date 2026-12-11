#include "DocumentRecoveryDialog.h"

#include "UI/Dialogs/Base/MessageDialog.h"

#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>

#include <QDateTime>
#include <QFileInfo>
#include <QHeaderView>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {
    QString displayName(const AutoRecover::RecoveryCandidate &candidate) {
        const auto &metadata = candidate.metadata;
        if (!metadata.projectName.isEmpty())
            return metadata.projectName;
        const auto baseName = QFileInfo(metadata.originalPath).completeBaseName();
        if (!baseName.isEmpty())
            return baseName;
        return DocumentRecoveryDialog::tr("Untitled project");
    }

    // Absolute paths are the useful part; the clock time alone does not say how old a backup is.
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
                                               QWidget *parent)
    : Dialog(parent), m_candidates(std::move(candidates)) {
    setWindowTitle(tr("Document Recovery"));
    setTitle(tr("Found %1 unsaved document(s)").arg(m_candidates.size()));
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
    setMessage(message);
    setMinimumSize(720, 400);
    setWindowModality(Qt::WindowModal);

    m_tree = new QTreeWidget;
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({tr("Project"), tr("Location"), tr("Backup")});
    m_tree->setRootIsDecorated(false);
    m_tree->setSelectionMode(QAbstractItemView::NoSelection);
    m_tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);

    for (const auto &candidate : m_candidates)
        addRow(candidate);

    const auto layout = new QVBoxLayout;
    layout->addWidget(m_tree);
    layout->setContentsMargins({});
    body()->setLayout(layout);
    m_tree->resizeColumnToContents(2);

    m_btnRecover = new AccentButton(tr("Recover"));
    m_btnDelete = new Button(tr("Ignore and Delete"));
    m_btnLater = new Button(tr("Remind Me Later"));
    connect(m_btnRecover, &Button::clicked, this, &Dialog::accept);
    connect(m_btnDelete, &Button::clicked, this, &DocumentRecoveryDialog::onDeleteClicked);
    connect(m_btnLater, &Button::clicked, this, &Dialog::reject);
    setPositiveButton(m_btnRecover, QDialogButtonBox::AcceptRole);
    setNegativeButton(m_btnLater, QDialogButtonBox::RejectRole);
    setNeutralButton(m_btnDelete, QDialogButtonBox::DestructiveRole);

    connect(m_tree, &QTreeWidget::itemChanged, this,
            [this] { updateRecoverButton(); });
    updateRecoverButton();
}

void DocumentRecoveryDialog::addRow(const AutoRecover::RecoveryCandidate &candidate) {
    const auto item = new QTreeWidgetItem;
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    // Only entries whose original file is untouched start checked: restoring the others detaches
    // the document from its file, which must be a deliberate choice.
    item->setCheckState(0, candidate.state == AutoRecover::CandidateState::Recoverable
                               ? Qt::Checked
                               : Qt::Unchecked);
    item->setText(0, displayName(candidate));
    if (!candidate.restorePath.isEmpty()) {
        item->setText(1, candidate.restorePath);
    } else if (candidate.state == AutoRecover::CandidateState::FileModified) {
        item->setText(1, tr("The file changed after this backup"));
    } else {
        item->setText(1, tr("Not saved to a file"));
    }
    item->setText(2, backupTime(candidate.metadata.writtenAt));
    m_tree->addTopLevelItem(item);
}

QList<AutoRecover::RecoveryCandidate> DocumentRecoveryDialog::selectedCandidates() const {
    QList<AutoRecover::RecoveryCandidate> result;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        if (m_tree->topLevelItem(i)->checkState(0) == Qt::Checked)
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
    // Deleting is the only destructive choice in this flow, so the confirmation uses the
    // application's dialog and names the consequence instead of a generic OK button.
    MessageDialog dialog(
        tr("Delete automatic backups"),
        tr("Delete %1 automatic backup(s)? Their unsaved content will be lost.")
            .arg(m_candidates.size()),
        this);
    dialog.setProjectModal();
    dialog.addButton(tr("Cancel"), -1, QDialogButtonBox::RejectRole);
    dialog.addButton(tr("Delete"), 1, QDialogButtonBox::DestructiveRole);
    if (dialog.exec() != 1)
        return;
    m_deleteRequested = true;
    accept();
}

void DocumentRecoveryDialog::updateRecoverButton() const {
    m_btnRecover->setEnabled(!selectedCandidates().isEmpty());
}
