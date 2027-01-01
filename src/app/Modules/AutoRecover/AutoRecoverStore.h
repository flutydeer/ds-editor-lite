#ifndef AUTORECOVERSTORE_H
#define AUTORECOVERSTORE_H

#include "Global/AppOptionsGlobal.h"
#include <lite/Support/FileTarget.h>
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

// On-disk storage and start-up judgment for the automatic recovery backups.
//
// A backup is a pair of files in the application data directory: the encoded project content and
// its metadata. The metadata is written last and acts as the commit marker, so a process that dies
// mid-write never leaves a readable half backup behind. The last known file identity and content
// digest decide whether a recovered document may still be linked to its original file.
namespace AutoRecover {

    inline constexpr int kMetadataSchema = 1;
    inline constexpr int kDefaultRetentionDays = AppOptionsGlobal::defaultRecoveryRetentionDays;

    // Only recognized snapshots from earlier sessions participate in retention and quota eviction.
    inline constexpr qint64 kQuotaBytes = 200LL * 1024 * 1024;

    struct BackupMetadata {
        int schema = kMetadataSchema;
        QString backupId;
        // Empty for a project that was never saved to a file.
        QString originalPath;
        // Editor session that wrote this backup. A later snapshot of one session fully contains
        // the earlier one, so only same-session copies may be discarded as duplicates. Older
        // builds wrote no such field, and an empty value means the session is unknown.
        QString sessionId;
        QString projectName;
        QDateTime writtenAt;
        QString appVersion;
        qint64 contentSize = -1;
        bool hasBaseline = false;
        qint64 baselineSize = -1;
        qint64 baselineModifiedMs = -1;
        QString baselineFileId;
        QByteArray baselineSha256;
        void setBaseline(const FileSystem::FileVersion &version);
        // Serialization complaints recorded while the snapshot was taken. The content is still kept.
        QString validationError;
        // Content that cannot be read back is hidden from recovery instead of being deleted, so a
        // parsing defect or a format change cannot destroy the only copy of the user's work.
        bool skipped = false;
    };

    enum class CandidateState {
        // The original file is gone, was deleted, or still matches the recorded baseline, so the
        // restored document may keep the original path.
        Recoverable,
        // The original file changed after the backup was written, so the restored document must not
        // take over that path.
        FileModified,
    };

    struct RecoveryCandidate {
        BackupMetadata metadata;
        // Empty when the restored document must be detached from any file.
        QString restorePath;
        CandidateState state = CandidateState::Recoverable;
    };

    struct ScanReport {
        QList<RecoveryCandidate> candidates;
        // Failed paths are reported separately from completed removals.
        QStringList removalFailures;
        // Leftovers of an interrupted write: no usable backup ever existed here.
        int discarded = 0;
        // Backups whose content already equals the project file on disk.
        int unchanged = 0;
        // Unrecognized or unreadable pairs stay on disk for manual recovery.
        int unreadable = 0;
        int expired = 0;
        // Same-session snapshots replaced by a newer one and removed.
        int duplicates = 0;
        // Independent histories of a file another backup already claims; they are offered without
        // that path instead of being deleted.
        int detached = 0;
    };

    [[nodiscard]] QString directoryPath();
    [[nodiscard]] QString newSessionId();
    [[nodiscard]] QString contentPath(const QString &backupId);
    [[nodiscard]] QString metadataPath(const QString &backupId);
    [[nodiscard]] bool ensureDirectory();

    // Publishes the content first and the metadata second. Both files are written atomically.
    bool writeBackup(const BackupMetadata &metadata, const QByteArray &content, QString *error);
    bool writeMetadata(const BackupMetadata &metadata, QString *error);
    [[nodiscard]] std::optional<BackupMetadata> readMetadata(const QString &filePath);
    // Returns the path of the first file that could not be removed, if any.
    QString removeBackup(const QString &backupId);

    // Only matching, supported pairs can participate in automatic recovery.
    [[nodiscard]] QList<BackupMetadata> pendingBackups();
    // Disabling recovery also affects hidden and unpaired content. Capture the IDs before
    // asking for confirmation and delete only the approved snapshots.
    [[nodiscard]] QSet<QString> storedBackupIds();
    [[nodiscard]] int storedBackupCount();
    [[nodiscard]] QStringList removeBackups(const QSet<QString> &backupIds);

    // Startup scans exclude this process's writers and any older snapshots adopted by a live
    // document. Explicit deletion uses the complete list of stored IDs instead.
    [[nodiscard]] ScanReport scan(const QSet<QString> &openPaths, int retentionDays,
                                  qint64 quotaBytes = kQuotaBytes,
                                  const QSet<QString> &ownedBackupIds = {});

    // The path a candidate may still be restored to. The scan approves it from the fingerprint it
    // read, but another program can rewrite the file while the dialog waits for an answer, so the
    // restore asks again here and drops the path instead of letting a save overwrite those changes.
    [[nodiscard]] QString restorablePath(const RecoveryCandidate &candidate,
                                         FileSystem::FileVersion *version = nullptr);
}

#endif // AUTORECOVERSTORE_H
