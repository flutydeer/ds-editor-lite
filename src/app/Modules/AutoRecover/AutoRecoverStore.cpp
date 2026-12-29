#include "AutoRecoverStore.h"

#include "Bootstrap/AppDataPaths.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"

#include <lite/ProjectConverters/DspxProjectParser.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>

namespace {
    Q_LOGGING_CATEGORY(lcAutoRecover, "ds-editor-lite.autorecover")

    constexpr auto kContentSuffix = ".dspx";
    constexpr auto kMetadataSuffix = ".json";

    constexpr auto kSchemaKey = "schema";
    constexpr auto kBackupIdKey = "backupId";
    constexpr auto kOriginalPathKey = "originalPath";
    constexpr auto kSessionIdKey = "sessionId";
    constexpr auto kProjectNameKey = "projectName";
    constexpr auto kWrittenAtKey = "writtenAt";
    constexpr auto kAppVersionKey = "appVersion";
    constexpr auto kContentSizeKey = "contentSize";
    constexpr auto kBaselineKey = "baseline";
    constexpr auto kBaselineSizeKey = "size";
    constexpr auto kBaselineModifiedMsKey = "modifiedMs";
    constexpr auto kBaselineFileIdKey = "fileId";
    constexpr auto kBaselineSha256Key = "sha256";
    constexpr auto kValidationErrorKey = "validationError";
    constexpr auto kSkippedKey = "skipped";

    // A scan can start late or sit in the task queue while more windows begin writing.
    // The per-launch namespace also covers writers created after the scan was scheduled.
    const QString &sessionPrefix() {
        static const QString prefix = QUuid::createUuid().toString(QUuid::WithoutBraces) + u':';
        return prefix;
    }

    bool writeFileAtomically(const QString &path, const QByteArray &bytes, QString *error) {
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            if (error != nullptr)
                *error = file.errorString();
            return false;
        }
        if (file.write(bytes) != bytes.size() || !file.flush()) {
            if (error != nullptr)
                *error = file.errorString();
            file.cancelWriting();
            return false;
        }
        if (!file.commit()) {
            if (error != nullptr)
                *error = file.errorString();
            return false;
        }
        return true;
    }

    QString removeIfPresent(const QString &path) {
        QFile file(path);
        if (!file.exists() || file.remove())
            return {};
        qCWarning(lcAutoRecover) << "Cannot remove" << path << file.errorString();
        return path;
    }

    std::optional<QByteArray> readFile(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return std::nullopt;
        auto bytes = file.readAll();
        if (file.error() != QFileDevice::NoError)
            return std::nullopt;
        return bytes;
    }

    QJsonObject toJson(const AutoRecover::BackupMetadata &metadata) {
        QJsonObject object;
        object[kSchemaKey] = metadata.schema;
        object[kBackupIdKey] = metadata.backupId;
        object[kOriginalPathKey] = metadata.originalPath;
        object[kSessionIdKey] = metadata.sessionId;
        object[kProjectNameKey] = metadata.projectName;
        object[kWrittenAtKey] = metadata.writtenAt.toString(Qt::ISODateWithMs);
        object[kAppVersionKey] = metadata.appVersion;
        object[kContentSizeKey] = metadata.contentSize;
        object[kValidationErrorKey] = metadata.validationError;
        object[kSkippedKey] = metadata.skipped;
        if (metadata.hasBaseline) {
            QJsonObject baseline;
            baseline[kBaselineSizeKey] = metadata.baselineSize;
            baseline[kBaselineModifiedMsKey] = metadata.baselineModifiedMs;
            baseline[kBaselineFileIdKey] = metadata.baselineFileId;
            baseline[kBaselineSha256Key] = QString::fromLatin1(metadata.baselineSha256.toHex());
            object[kBaselineKey] = baseline;
        }
        return object;
    }

    std::optional<AutoRecover::BackupMetadata> parseMetadata(const QByteArray &bytes) {
        const auto document = QJsonDocument::fromJson(bytes);
        if (!document.isObject())
            return std::nullopt;
        const auto object = document.object();
        if (object[kSchemaKey].toInt() != AutoRecover::kMetadataSchema ||
            !object[kOriginalPathKey].isString())
            return std::nullopt;
        AutoRecover::BackupMetadata metadata;
        metadata.backupId = object[kBackupIdKey].toString();
        metadata.originalPath = object[kOriginalPathKey].toString();
        metadata.sessionId = object[kSessionIdKey].toString();
        metadata.projectName = object[kProjectNameKey].toString();
        metadata.writtenAt = QDateTime::fromString(object[kWrittenAtKey].toString(),
                                                   Qt::ISODateWithMs);
        if (metadata.backupId.isEmpty() || !metadata.writtenAt.isValid())
            return std::nullopt;
        metadata.appVersion = object[kAppVersionKey].toString();
        metadata.contentSize = object[kContentSizeKey].toInteger(-1);
        metadata.validationError = object[kValidationErrorKey].toString();
        metadata.skipped = object[kSkippedKey].toBool(false);
        const auto baseline = object[kBaselineKey].toObject();
        if (!baseline.isEmpty()) {
            metadata.hasBaseline = true;
            metadata.baselineSize = baseline[kBaselineSizeKey].toInteger(-1);
            metadata.baselineModifiedMs = baseline[kBaselineModifiedMsKey].toInteger(-1);
            metadata.baselineFileId = baseline[kBaselineFileIdKey].toString();
            metadata.baselineSha256 =
                QByteArray::fromHex(baseline[kBaselineSha256Key].toString().toLatin1());
        }
        return metadata;
    }

    bool baselineMatches(const AutoRecover::BackupMetadata &metadata,
                         const FileSystem::FileVersion &version) {
        // A legacy size and timestamp alone cannot establish that the original still matches.
        return metadata.hasBaseline && version.known() && version.target.exists() &&
               version.target.size == metadata.baselineSize &&
               version.target.identity() == metadata.baselineFileId &&
               version.sha256 == metadata.baselineSha256;
    }

    bool sameFilePath(const QString &lhs, const QString &rhs) {
        if (lhs.isEmpty() || rhs.isEmpty())
            return false;
        return DocumentWorkflowPathUtils::projectPathsEqual(lhs, rhs);
    }

    struct StoredBackup {
        AutoRecover::BackupMetadata metadata;
        QFileInfo content;
    };

    std::optional<StoredBackup> inspectBackup(const QFileInfo &metadataFile) {
        const auto metadata = AutoRecover::readMetadata(metadataFile.absoluteFilePath());
        if (!metadata || metadata->backupId != metadataFile.completeBaseName())
            return std::nullopt;
        const QFileInfo content(AutoRecover::contentPath(metadata->backupId));
        if (content.exists() && !content.isFile())
            return std::nullopt;
        // An empty or missing payload can be cleaned up. A nonempty mismatched one cannot.
        if (content.size() > 0 && (metadata->contentSize != content.size() ||
                                   metadataFile.lastModified() < content.lastModified()))
            return std::nullopt;
        return StoredBackup{*metadata, content};
    }
}

namespace AutoRecover {

    void BackupMetadata::setBaseline(const FileSystem::FileVersion &version) {
        hasBaseline = version.known() && version.target.exists();
        baselineSize = version.target.size;
        baselineModifiedMs = hasBaseline ? version.target.modifiedMs() : -1;
        baselineFileId = version.target.identity();
        baselineSha256 = version.sha256;
    }

    QString directoryPath() {
        return QDir(AppDataPaths::applicationData()).filePath(QStringLiteral("AutoRecover"));
    }

    QString newSessionId() {
        return sessionPrefix() + QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    QString contentPath(const QString &backupId) {
        return QDir(directoryPath()).filePath(backupId + QLatin1String(kContentSuffix));
    }

    QString metadataPath(const QString &backupId) {
        return QDir(directoryPath()).filePath(backupId + QLatin1String(kMetadataSuffix));
    }

    bool ensureDirectory() {
        const QDir dir(directoryPath());
        if (dir.exists())
            return true;
        return QDir().mkpath(dir.path());
    }

    bool writeBackup(const BackupMetadata &metadata, const QByteArray &content, QString *error) {
        if (content.isEmpty()) {
            if (error)
                *error = QStringLiteral("The automatic recovery snapshot is empty");
            return false;
        }
        if (!ensureDirectory()) {
            if (error != nullptr)
                *error = QStringLiteral("The automatic recovery directory cannot be created");
            return false;
        }
        auto payload = metadata;
        payload.contentSize = content.size();
        if (!writeFileAtomically(contentPath(metadata.backupId), content, error))
            return false;
        return writeMetadata(payload, error);
    }

    bool writeMetadata(const BackupMetadata &metadata, QString *error) {
        if (!ensureDirectory()) {
            if (error != nullptr)
                *error = QStringLiteral("The automatic recovery directory cannot be created");
            return false;
        }
        const auto bytes = QJsonDocument(toJson(metadata)).toJson(QJsonDocument::Indented);
        return writeFileAtomically(metadataPath(metadata.backupId), bytes, error);
    }

    std::optional<BackupMetadata> readMetadata(const QString &filePath) {
        const auto bytes = readFile(filePath);
        return bytes ? parseMetadata(*bytes) : std::nullopt;
    }

    QString removeBackup(const QString &backupId) {
        if (backupId.isEmpty())
            return {};
        // Keep the metadata if the content is locked so the pair can still be recovered.
        if (const auto failed = removeIfPresent(contentPath(backupId)); !failed.isEmpty())
            return failed;
        return removeIfPresent(metadataPath(backupId));
    }

    QList<BackupMetadata> pendingBackups() {
        QList<BackupMetadata> result;
        const QDir dir(directoryPath());
        if (!dir.exists())
            return result;
        const auto entries =
            dir.entryInfoList({QStringLiteral("*") + QLatin1String(kMetadataSuffix)}, QDir::Files);
        for (const auto &entry : entries) {
            const auto backup = inspectBackup(entry);
            if (backup && backup->content.size() > 0 && !backup->metadata.skipped)
                result.append(backup->metadata);
        }
        return result;
    }

    QSet<QString> storedBackupIds() {
        QSet<QString> ids;
        const QDir dir(directoryPath());
        const auto files = dir.entryInfoList({QStringLiteral("*") + QLatin1String(kContentSuffix)},
                                             QDir::Files | QDir::Hidden | QDir::NoSymLinks);
        for (const auto &file : files) {
            const auto id = file.completeBaseName();
            if (!id.isEmpty() && file.size() > 0)
                ids.insert(id);
        }
        return ids;
    }

    int storedBackupCount() {
        return static_cast<int>(storedBackupIds().size());
    }

    QStringList removeBackups(const QSet<QString> &backupIds) {
        const QDir dir(directoryPath());
        if (!dir.exists())
            return {};
        if (!dir.isReadable())
            return {dir.absolutePath()};
        QStringList failures;
        for (const auto &id : backupIds) {
            if (const auto failed = removeBackup(id); !failed.isEmpty())
                failures.append(failed);
        }
        return failures;
    }

    ScanReport scan(const QSet<QString> &openPaths, const int retentionDays,
                    const qint64 quotaBytes, const QSet<QString> &ownedBackupIds) {
        ScanReport report;
        const QDir dir(directoryPath());
        if (!dir.exists())
            return report;

        const auto recordRemoval = [&](const QString &failed, int &count) {
            if (!failed.isEmpty()) {
                report.removalFailures.append(failed);
                return false;
            }
            ++count;
            return true;
        };

        // A content file without its commit marker may still be in flight. Leave it available
        // both to the writer and to manual recovery if the marker never arrives.
        QList<StoredBackup> kept;
        qint64 totalBytes = 0;
        const auto cutoff =
            retentionDays > 0 ? QDateTime::currentDateTime().addDays(-retentionDays) : QDateTime();
        const auto metadataFiles =
            dir.entryInfoList({QStringLiteral("*") + QLatin1String(kMetadataSuffix)}, QDir::Files);
        for (const auto &metadataFile : metadataFiles) {
            if (ownedBackupIds.contains(metadataFile.completeBaseName()))
                continue;
            const auto backup = inspectBackup(metadataFile);
            if (!backup) {
                // A newer schema, damaged metadata or a sharing failure cannot authorize deletion.
                ++report.unreadable;
                continue;
            }
            if (backup->metadata.sessionId.startsWith(sessionPrefix()))
                continue;
            const auto &id = backup->metadata.backupId;
            if (backup->content.size() == 0) {
                recordRemoval(removeBackup(id), report.discarded);
                continue;
            }
            if (cutoff.isValid() && backup->metadata.writtenAt < cutoff) {
                recordRemoval(removeBackup(id), report.expired);
                continue;
            }
            kept.append(*backup);
            totalBytes += backup->content.size();
        }

        // Evict oldest first. A locked backup must not cause newer work to be deleted instead.
        if (totalBytes > quotaBytes) {
            std::sort(kept.begin(), kept.end(), [](const auto &lhs, const auto &rhs) {
                return lhs.metadata.writtenAt < rhs.metadata.writtenAt;
            });
            while (!kept.isEmpty() && totalBytes > quotaBytes) {
                const auto &entry = kept.first();
                if (!recordRemoval(removeBackup(entry.metadata.backupId), report.expired)) {
                    // If only the metadata remains, there is no content left to offer.
                    if (!QFileInfo::exists(entry.content.absoluteFilePath()))
                        kept.removeFirst();
                    break;
                }
                totalBytes -= entry.content.size();
                kept.removeFirst();
            }
        }

        for (auto &entry : kept) {
            if (entry.metadata.skipped)
                continue;
            const auto content = readFile(entry.content.absoluteFilePath());
            if (!content || content->isEmpty()) {
                // A nonempty file may be temporarily locked. Retry it on the next scan.
                ++report.unreadable;
                continue;
            }
            if (!DspxProjectParser::parse(*content).success()) {
                // Keep the bytes: this judgment can be wrong, and the file is the only copy.
                entry.metadata.skipped = true;
                QString ignored;
                writeMetadata(entry.metadata, &ignored);
                ++report.unreadable;
                continue;
            }

            RecoveryCandidate candidate;
            candidate.metadata = entry.metadata;
            const bool hasOriginal = !candidate.metadata.originalPath.isEmpty();
            const auto original = QFileInfo(candidate.metadata.originalPath);
            bool openedElsewhere = false;
            for (const auto &openPath : openPaths) {
                if (sameFilePath(openPath, candidate.metadata.originalPath)) {
                    openedElsewhere = true;
                    break;
                }
            }

            if (!hasOriginal) {
                candidate.state = CandidateState::Recoverable;
            } else if (openedElsewhere) {
                // Restoring into a path another document already owns would trip the path
                // ownership check, so treat it as a conflict and restore without a file.
                candidate.state = CandidateState::FileModified;
            } else {
                const auto version = FileSystem::FileVersion::read(original.absoluteFilePath());
                if (version.known() && version.target.exists() &&
                    version.matches(FileSystem::FileVersion::fromBytes(version.target, *content))) {
                    recordRemoval(removeBackup(candidate.metadata.backupId), report.unchanged);
                    continue;
                }
                if (version.known() &&
                    (!version.target.exists() || baselineMatches(candidate.metadata, version))) {
                    candidate.state = CandidateState::Recoverable;
                    candidate.restorePath = candidate.metadata.originalPath;
                } else {
                    candidate.state = CandidateState::FileModified;
                }
            }
            report.candidates.append(candidate);
        }

        // A snapshot supersedes another only when both came from one editor session: the scheduler
        // removes the older file as soon as the newer one commits, so a pair left from the same
        // session is the remains of a crash between that commit and the removal. Backups written by
        // different sessions are independent histories of the same file - the user may have chosen
        // to handle an older one later - so they are all offered, and only the newest may claim the
        // original path.
        std::sort(report.candidates.begin(), report.candidates.end(),
                  [](const RecoveryCandidate &lhs, const RecoveryCandidate &rhs) {
                      return lhs.metadata.writtenAt > rhs.metadata.writtenAt;
                  });
        QList<RecoveryCandidate> unique;
        for (auto &candidate : report.candidates) {
            if (candidate.metadata.originalPath.isEmpty()) {
                unique.append(candidate);
                continue;
            }
            const auto sharesPath = [&](const RecoveryCandidate &existing) {
                return sameFilePath(existing.metadata.originalPath,
                                    candidate.metadata.originalPath);
            };
            const bool superseded =
                !candidate.metadata.sessionId.isEmpty() &&
                std::any_of(unique.cbegin(), unique.cend(), [&](const auto &existing) {
                    return sharesPath(existing) &&
                           existing.metadata.sessionId == candidate.metadata.sessionId;
                });
            if (superseded) {
                recordRemoval(removeBackup(candidate.metadata.backupId), report.duplicates);
                continue;
            }
            if (std::any_of(unique.cbegin(), unique.cend(), sharesPath)) {
                // The path belongs to the newest backup of it. This independent history keeps its
                // content and restores detached, like any other candidate that cannot own the path.
                candidate.restorePath.clear();
                candidate.state = CandidateState::FileModified;
                ++report.detached;
            }
            unique.append(candidate);
        }
        report.candidates = unique;

        qCDebug(lcAutoRecover) << "scanned backups" << "candidates=" << report.candidates.size()
                               << "discarded=" << report.discarded
                               << "removalFailures=" << report.removalFailures.size()
                               << "unchanged=" << report.unchanged
                               << "unreadable=" << report.unreadable << "expired=" << report.expired
                               << "duplicates=" << report.duplicates
                               << "detached=" << report.detached;
        return report;
    }

    QString restorablePath(const RecoveryCandidate &candidate, FileSystem::FileVersion *version) {
        if (candidate.restorePath.isEmpty())
            return {};
        const auto current = FileSystem::FileVersion::read(candidate.restorePath);
        if (!current.known() ||
            (current.target.exists() && !baselineMatches(candidate.metadata, current)))
            return {};
        if (version)
            *version = current;
        return candidate.restorePath;
    }
}
