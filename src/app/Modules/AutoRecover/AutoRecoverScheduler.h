#ifndef AUTORECOVERSCHEDULER_H
#define AUTORECOVERSCHEDULER_H

#include "AutoRecoverStore.h"

#include <QObject>
#include <QString>
#include <QTimer>

class AppContext;
class AutoRecoverWriteTask;

// Keeps one automatic recovery backup up to date for a single document.
//
// History signals never write a backup directly: they only reset an idle timer, and the snapshot
// itself is driven by a single write entry. Holding an undo shortcut therefore cannot raise the
// write rate. A backup only exists while the document is off its save point, and the normal close
// path removes it, so a leftover backup is itself the evidence of an abnormal exit.
class AutoRecoverScheduler final : public QObject {
    Q_OBJECT
public:
    explicit AutoRecoverScheduler(AppContext *context, QObject *parent = nullptr);
    ~AutoRecoverScheduler() override;

    // Drops the current backup and forgets its identity, e.g. when the user closed the document
    // without saving.
    void discardBackup();
    // Cancel an outstanding publication. The caller owns cleanup of confirmed snapshots.
    void stopTrackingBackup();
    [[nodiscard]] QString backupId() const;

    // Test seam for the snapshot delays and for the quiet period that keeps a snapshot out of the
    // middle of a burst of edits.
    void setTimings(int firstSnapshotDelayMs, int snapshotIntervalMs, int quietMs);

    // Records the fingerprint of the file the document is based on; called after every document
    // commit, so a load, a save and a restore all anchor their own file. Returning to the save
    // point does not: the file may have been rewritten by another program in the meantime, and
    // reading it there would present those changes as this document's own baseline.
    void captureBaseline();

signals:
    void backupWritten(const QString &backupId);

private:
    void onHistoryChanged();
    void onArmTimeout();
    void onWriteFinished(AutoRecoverWriteTask *task);
    void armTimer(int delayMs);
    void takeSnapshot();
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] bool canSchedule() const;
    [[nodiscard]] bool documentBlocked() const;
    [[nodiscard]] int currentDelayMs() const;

    AppContext *m_context;
    QTimer m_armTimer;
    QTimer m_idleTimer;
    // The last committed pair stays readable while this session retries its unpublished copy.
    // A retry ID is never adopted from the recovery directory.
    QString m_backupId;
    QString m_pendingBackupId;
    // Identity of this document session, written into every backup it publishes. Scanning compares
    // it to tell a leftover of our own interrupted publication from another session's history.
    QString m_sessionId;
    AutoRecoverWriteTask *m_write = nullptr;

    QString m_baselinePath;
    bool m_hasBaseline = false;
    qint64 m_baselineSize = -1;
    qint64 m_baselineModifiedMs = -1;

    bool m_firstSnapshotPending = true;
    int m_backoffFactor = 1;
    int m_encodeCostMs = 0;
    int m_firstSnapshotDelayMs = 30000;
    int m_snapshotIntervalMs = 5 * 60 * 1000;
    int m_quietMs = 1000;
};

#endif // AUTORECOVERSCHEDULER_H
