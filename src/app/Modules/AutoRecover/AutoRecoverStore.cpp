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
    constexpr auto kValidationErrorKey = "validationError";
    constexpr auto kSkippedKey = "skipped";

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
            object[kBaselineKey] = baseline;
        }
        return object;
    }

    std::optional<AutoRecover::BackupMetadata> parseMetadata(const QByteArray &bytes) {
        const auto document = QJsonDocument::fromJson(bytes);
        if (!document.isObject())
            return std::nullopt;
        const auto object = document.object();
        if (!object.contains(kBackupIdKey))
            return std::nullopt;
        AutoRecover::BackupMetadata metadata;
        metadata.schema = object[kSchemaKey].toInt(AutoRecover::kMetadataSchema);
        if (metadata.schema > AutoRecover::kMetadataSchema)
            return std::nullopt;
        metadata.backupId = object[kBackupIdKey].toString();
        metadata.originalPath = object[kOriginalPathKey].toString();
        metadata.sessionId = object[kSessionIdKey].toString();
        metadata.projectName = object[kProjectNameKey].toString();
        metadata.writtenAt = QDateTime::fromString(object[kWrittenAtKey].toString(),
                                                   Qt::ISODateWithMs);
        metadata.appVersion = object[kAppVersionKey].toString();
        metadata.contentSize = static_cast<qint64>(object[kContentSizeKey].toDouble(-1));
        metadata.validationError = object[kValidationErrorKey].toString();
        metadata.skipped = object[kSkippedKey].toBool(false);
        const auto baseline = object[kBaselineKey].toObject();
        if (!baseline.isEmpty()) {
            metadata.hasBaseline = true;
            metadata.baselineSize = static_cast<qint64>(baseline[kBaselineSizeKey].toDouble(-1));
            metadata.baselineModifiedMs =
                static_cast<qint64>(baseline[kBaselineModifiedMsKey].toDouble(-1));
        }
        return metadata;
    }

    // Fingerprint recorded at the last save point. A file whose size and modification time still
    // match is the file the project was saved to, so a recovered document may link to it again.
    bool baselineMatches(const AutoRecover::BackupMetadata &metadata, const QFileInfo &file) {
        if (!metadata.hasBaseline)
            return false;
        return file.size() == metadata.baselineSize &&
               file.lastModified().toMSecsSinceEpoch() == metadata.baselineModifiedMs;
    }

    bool sameFilePath(const QString &lhs, const QString &rhs) {
        if (lhs.isEmpty() || rhs.isEmpty())
            return false;
        return DocumentWorkflowPathUtils::projectPathsEqual(lhs, rhs);
    }

    QDateTime effectiveWrittenAt(const AutoRecover::BackupMetadata &metadata,
                                 const QFileInfo &metadataFile) {
        if (metadata.writtenAt.isValid())
            return metadata.writtenAt;
        return metadataFile.lastModified();
    }
}

namespace AutoRecover {

    QString directoryPath() {
        return QDir(AppDataPaths::applicationData()).filePath(QStringLiteral("AutoRecover"));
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
        if (!ensureDirectory()) {
            if (error != nullptr)
                *error = QStringLiteral("The automatic recovery directory cannot be created");
            return false;
        }
        auto payload = metadata;
        payload.contentSize = content.size();
        if (!writeFileAtomically(contentPath(metadata.backupId), content, error))
            return false;
        if (!writeMetadata(payload, error)) {
            QFile::remove(contentPath(metadata.backupId));
            return false;
        }
        return true;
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
            const auto metadata = readMetadata(entry.absoluteFilePath());
            if (!metadata || metadata->skipped)
                continue;
            if (!QFileInfo::exists(contentPath(metadata->backupId)))
                continue;
            result.append(*metadata);
        }
        return result;
    }

    int storedBackupCount() {
        int count = 0;
        const QDir dir(directoryPath());
        if (!dir.exists())
            return 0;
        const auto entries =
            dir.entryInfoList({QStringLiteral("*") + QLatin1String(kMetadataSuffix)}, QDir::Files);
        for (const auto &entry : entries) {
            const auto backupId = entry.completeBaseName();
            const auto metadata = readMetadata(entry.absoluteFilePath());
            if (!metadata || metadata->backupId != backupId)
                continue;
            const auto content = QFileInfo(contentPath(backupId));
            // The same interrupted write the scan discards: no backup ever existed here.
            if (!content.isFile() || content.size() <= 0 ||
                entry.lastModified() < content.lastModified())
                continue;
            ++count;
        }
        return count;
    }

    QStringList removeAll() {
        const QDir dir(directoryPath());
        if (!dir.exists())
            return {};
        if (!dir.isReadable())
            return {dir.absolutePath()};
        // Include incomplete pairs, but leave unrelated files in the recovery folder alone.
        const QStringList patterns{QStringLiteral("*") + QLatin1String(kContentSuffix),
                                   QStringLiteral("*") + QLatin1String(kMetadataSuffix)};
        QSet<QString> ids;
        const auto files = dir.entryInfoList(patterns, QDir::Files | QDir::Hidden | QDir::System);
        for (const auto &file : files)
            ids.insert(file.completeBaseName());
        QStringList failures;
        for (const auto &id : ids) {
            if (const auto failed = removeBackup(id); !failed.isEmpty())
                failures.append(failed);
        }
        return failures;
    }

    ScanReport scan(const QSet<QString> &openPaths, const int retentionDays) {
        ScanReport report;
        const QDir dir(directoryPath());
        if (!dir.exists())
            return report;

        struct Entry {
            BackupMetadata metadata;
            QFileInfo metadataFile;
            QFileInfo content;
        };

        const auto recordRemoval = [&](const QString &failed, int &count) {
            if (!failed.isEmpty()) {
                report.removalFailures.append(failed);
                return false;
            }
            ++count;
            return true;
        };

        // Inventory the content before the metadata. A snapshot published by a live document while
        // this scan runs writes its content after this listing, so it can never be mistaken for a
        // leftover and deleted while its metadata is still being committed.
        const auto contentFiles =
            dir.entryInfoList({QStringLiteral("*") + QLatin1String(kContentSuffix)}, QDir::Files);

        QSet<QString> paired;
        QList<Entry> kept;
        qint64 totalBytes = 0;
        const auto cutoff =
            retentionDays > 0 ? QDateTime::currentDateTime().addDays(-retentionDays) : QDateTime();
        const auto metadataFiles =
            dir.entryInfoList({QStringLiteral("*") + QLatin1String(kMetadataSuffix)}, QDir::Files);
        for (const auto &metadataFile : metadataFiles) {
            const auto backupId = metadataFile.completeBaseName();
            paired.insert(backupId);
            const auto content = QFileInfo(contentPath(backupId));
            // A metadata file that is missing its content, or that is older than the content it
            // describes, is the remains of an interrupted write. Nothing readable ever existed.
            if (!content.isFile() || content.size() <= 0 ||
                metadataFile.lastModified() < content.lastModified()) {
                recordRemoval(removeBackup(backupId), report.discarded);
                continue;
            }
            // A sharing violation is not evidence of a broken pair. Retry both files next time.
            const auto bytes = readFile(metadataFile.absoluteFilePath());
            if (!bytes) {
                ++report.unreadable;
                continue;
            }
            const auto metadata = parseMetadata(*bytes);
            if (!metadata || metadata->backupId != backupId ||
                (metadata->contentSize >= 0 && metadata->contentSize != content.size())) {
                recordRemoval(removeBackup(backupId), report.discarded);
                continue;
            }
            if (cutoff.isValid() && effectiveWrittenAt(*metadata, metadataFile) < cutoff) {
                recordRemoval(removeBackup(backupId), report.expired);
                continue;
            }
            kept.append({*metadata, metadataFile, content});
            totalBytes += content.size();
        }

        // Content without metadata cannot be named, dated or restored, so it is a leftover too.
        for (const auto &contentFile : contentFiles) {
            if (!paired.contains(contentFile.completeBaseName()))
                recordRemoval(removeIfPresent(contentFile.absoluteFilePath()), report.discarded);
        }

        // Evict oldest first. A locked backup must not cause newer work to be deleted instead.
        if (totalBytes > kQuotaBytes) {
            std::sort(kept.begin(), kept.end(), [](const Entry &lhs, const Entry &rhs) {
                return effectiveWrittenAt(lhs.metadata, lhs.metadataFile) <
                       effectiveWrittenAt(rhs.metadata, rhs.metadataFile);
            });
            while (!kept.isEmpty() && totalBytes > kQuotaBytes) {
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
            } else if (!original.isFile()) {
                candidate.state = CandidateState::Recoverable;
                candidate.restorePath = candidate.metadata.originalPath;
            } else if (original.size() == content->size() &&
                       readFile(original.absoluteFilePath()) == content) {
                recordRemoval(removeBackup(candidate.metadata.backupId), report.unchanged);
                continue;
            } else if (baselineMatches(candidate.metadata, original)) {
                candidate.state = CandidateState::Recoverable;
                candidate.restorePath = candidate.metadata.originalPath;
            } else {
                candidate.state = CandidateState::FileModified;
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

    QString restorablePath(const RecoveryCandidate &candidate) {
        if (candidate.restorePath.isEmpty())
            return {};
        const QFileInfo original(candidate.restorePath);
        // A file that is gone can be written again in its place without losing anything.
        if (!original.isFile())
            return candidate.restorePath;
        if (baselineMatches(candidate.metadata, original))
            return candidate.restorePath;
        return {};
    }

}
