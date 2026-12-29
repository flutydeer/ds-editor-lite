#ifndef AUTORECOVERSCANTASK_H
#define AUTORECOVERSCANTASK_H

#include "AutoRecoverStore.h"

#include <lite/Tasking/Task.h>

#include <QSet>

// Classifies the recovery backups left on disk. It reads and parses whole projects, so it runs off
// the application thread. The caller supplies open paths and snapshots owned by live documents.
class AutoRecoverScanTask final : public Task {
public:
    AutoRecoverScanTask(QSet<QString> openPaths, QSet<QString> ownedBackupIds, int retentionDays);

    [[nodiscard]] AutoRecover::ScanReport takeReport();

private:
    void runTask() override;

    QSet<QString> m_openPaths;
    QSet<QString> m_ownedBackupIds;
    int m_retentionDays = AutoRecover::kDefaultRetentionDays;
    AutoRecover::ScanReport m_report;
};

#endif // AUTORECOVERSCANTASK_H
