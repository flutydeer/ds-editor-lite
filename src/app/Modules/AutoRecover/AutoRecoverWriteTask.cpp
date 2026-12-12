#include "AutoRecoverWriteTask.h"

#include <utility>

AutoRecoverWriteTask::AutoRecoverWriteTask(AutoRecover::BackupMetadata metadata,
                                          QByteArray content)
    : m_metadata(std::move(metadata)), m_content(std::move(content)) {
}

bool AutoRecoverWriteTask::success() const {
    return m_success;
}

bool AutoRecoverWriteTask::discarded() const {
    return m_discarded;
}

QString AutoRecoverWriteTask::backupId() const {
    return m_metadata.backupId;
}

QString AutoRecoverWriteTask::error() const {
    return m_error;
}

void AutoRecoverWriteTask::requestDiscard() {
    m_discard.store(true, std::memory_order_release);
}

void AutoRecoverWriteTask::runTask() {
    m_success = AutoRecover::writeBackup(m_metadata, m_content, &m_error);
    if (m_discard.load(std::memory_order_acquire)) {
        AutoRecover::removeBackup(m_metadata.backupId);
        m_discarded = true;
    }
}
