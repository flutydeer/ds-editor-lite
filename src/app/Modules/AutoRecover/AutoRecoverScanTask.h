#ifndef AUTORECOVERSCANTASK_H
#define AUTORECOVERSCANTASK_H

#include "AutoRecoverStore.h"

#include <lite/Tasking/Task.h>

#include <QSet>

// Classifies the recovery backups left on disk. It reads and parses whole projects, so it runs off
// the application thread; the caller supplies the paths that are already open in this process.
class AutoRecoverScanTask final : public Task {
public:
    AutoRecoverScanTask(QSet<QString> openPaths, int retentionDays);

    [[nodiscard]] AutoRecover::ScanReport takeReport();

private:
    void runTask() override;

    QSet<QString> m_openPaths;
    int m_retentionDays = AutoRecover::kDefaultRetentionDays;
    AutoRecover::ScanReport m_report;
};

#endif // AUTORECOVERSCANTASK_H
