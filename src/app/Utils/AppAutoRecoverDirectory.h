#ifndef APP_AUTORECOVERDIRECTORY_H
#define APP_AUTORECOVERDIRECTORY_H

#include <QString>

namespace AppAutoRecoverDirectory {
    /// Returns the directory that holds the automatic recovery backups. The returned directory is
    /// NOT created by this function.
    QString resolveAutoRecoverDirectory();

    /// Creates the directory if needed and reveals it in the file explorer. Safe to call on any
    /// build (creates the directory only on demand).
    void openAutoRecoverDirectory();
} // namespace AppAutoRecoverDirectory

#endif // APP_AUTORECOVERDIRECTORY_H
