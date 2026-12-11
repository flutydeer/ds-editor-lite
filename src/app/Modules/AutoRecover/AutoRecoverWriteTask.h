#ifndef AUTORECOVERWRITETASK_H
#define AUTORECOVERWRITETASK_H

#include "AutoRecoverStore.h"

#include <lite/Tasking/Task.h>

#include <atomic>

// Publishes one recovery backup off the application thread. Only the file publication runs here:
// the project content is encoded before the task starts, because the model belongs to the
// application thread.
class AutoRecoverWriteTask final : public Task {
public:
    AutoRecoverWriteTask(AutoRecover::BackupMetadata metadata, QByteArray content);

    [[nodiscard]] bool success() const;
    [[nodiscard]] bool discarded() const;
    [[nodiscard]] QString backupId() const;
    [[nodiscard]] QString error() const;

    // The backup became obsolete before the write finished, so the files must not survive.
    void requestDiscard();

private:
    void runTask() override;

    AutoRecover::BackupMetadata m_metadata;
    QByteArray m_content;
    std::atomic_bool m_discard{false};
    bool m_success = false;
    bool m_discarded = false;
    QString m_error;
};

#endif // AUTORECOVERWRITETASK_H
