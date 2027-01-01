#include "AutoRecoverScanTask.h"

#include <utility>

AutoRecoverScanTask::AutoRecoverScanTask(QSet<QString> openPaths, QSet<QString> ownedBackupIds,
                                         const int retentionDays)
    : m_openPaths(std::move(openPaths)), m_ownedBackupIds(std::move(ownedBackupIds)),
      m_retentionDays(retentionDays) {
}

AutoRecover::ScanReport AutoRecoverScanTask::takeReport() {
    return std::move(m_report);
}

void AutoRecoverScanTask::runTask() {
    m_report =
        AutoRecover::scan(m_openPaths, m_retentionDays, AutoRecover::kQuotaBytes, m_ownedBackupIds);
}
