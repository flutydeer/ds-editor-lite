#pragma once

#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"

class QStandardItemModel;

class DocumentRecoveryDialog final : public QuickFormDialog {
    Q_OBJECT

public:
    explicit DocumentRecoveryDialog(QList<AutoRecover::RecoveryCandidate> candidates,
                                    WindowDialogs::Owner owner = {});
    ~DocumentRecoveryDialog() override;

    Q_INVOKABLE void toggleProject(int row);
    [[nodiscard]] QList<AutoRecover::RecoveryCandidate> selectedCandidates() const;
    [[nodiscard]] const QList<AutoRecover::RecoveryCandidate> &candidates() const;
    [[nodiscard]] bool deleteRequested() const;

private:
    void addRow(const AutoRecover::RecoveryCandidate &candidate);
    void onDeleteClicked();
    void updateCommands();

    QList<AutoRecover::RecoveryCandidate> m_candidates;
    QStandardItemModel *const m_projects;
    bool m_deleteRequested = false;
};
