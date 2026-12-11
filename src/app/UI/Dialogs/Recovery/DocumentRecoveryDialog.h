#ifndef DOCUMENTRECOVERYDIALOG_H
#define DOCUMENTRECOVERYDIALOG_H

#include "Modules/AutoRecover/AutoRecoverStore.h"

#include "UI/Dialogs/Base/Dialog.h"

#include <QList>

class AccentButton;
class Button;
class QTreeWidget;

// Lists the recovery backups left behind by an abnormal exit and lets the user restore them.
//
// The list only contains entries the user still has to decide about: backups that turned out to be
// unreadable, unchanged or obsolete never reach this dialog. Nothing here is destructive until the
// user asks for it, so the dialog offers to keep the backups and decide on a later start instead of
// restoring or deleting them now.
class DocumentRecoveryDialog final : public Dialog {
    Q_OBJECT

public:
    explicit DocumentRecoveryDialog(QList<AutoRecover::RecoveryCandidate> candidates,
                                    QWidget *parent = nullptr);

    [[nodiscard]] QList<AutoRecover::RecoveryCandidate> selectedCandidates() const;
    // Every listed candidate, used when the user confirmed deleting them instead of restoring.
    [[nodiscard]] const QList<AutoRecover::RecoveryCandidate> &candidates() const;
    // True when the user confirmed deleting every listed backup instead of restoring them.
    [[nodiscard]] bool deleteRequested() const;

private:
    void addRow(const AutoRecover::RecoveryCandidate &candidate);
    void onDeleteClicked();
    void updateRecoverButton() const;

    QList<AutoRecover::RecoveryCandidate> m_candidates;
    QTreeWidget *m_tree = nullptr;
    AccentButton *m_btnRecover = nullptr;
    Button *m_btnDelete = nullptr;
    Button *m_btnLater = nullptr;
    bool m_deleteRequested = false;
};

#endif // DOCUMENTRECOVERYDIALOG_H
