#include "GetInstalledPackagesTask.h"

#include <lite/PackageManager/PackageManager.h>
#include <lite/Tasking/Task.h>

GetInstalledPackagesTask::GetInstalledPackagesTask(QStringList searchPaths)
    : m_searchPaths(std::move(searchPaths)) {
    TaskStatus status;
    status.title = tr("Get Installed Packages");
    status.isIndetermine = true;
    setStatus(status);
}

void GetInstalledPackagesTask::runTask() {
    bool canceled = isTerminateRequested();
    if (!canceled) {
        result = packageManager->refreshInstalledPackages(m_searchPaths, [&] {
            canceled = isTerminateRequested();
            return !canceled;
        });
    }
    if (canceled) {
        result = GetInstalledPackagesError{GetInstalledPackagesErrorType::Canceled,
                                           QStringLiteral("Package scan canceled")};
    }
    if (!result) {
        auto failure = status();
        failure.runningStatus = canceled ? TaskGlobal::Warning : TaskGlobal::Error;
        failure.isIndetermine = false;
        failure.message = result.getError().message;
        setStatus(failure);
    }
}
