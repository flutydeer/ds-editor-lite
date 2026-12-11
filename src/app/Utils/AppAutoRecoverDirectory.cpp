#include "Utils/AppAutoRecoverDirectory.h"

#include "Modules/AutoRecover/AutoRecoverStore.h"

#include <QDir>
#include <QMCore/qmsystem.h>

namespace AppAutoRecoverDirectory {

    QString resolveAutoRecoverDirectory() {
        return AutoRecover::directoryPath();
    }

    void openAutoRecoverDirectory() {
        const auto dir = resolveAutoRecoverDirectory();
        QDir().mkpath(dir);
        QM::reveal(dir);
    }

} // namespace AppAutoRecoverDirectory
