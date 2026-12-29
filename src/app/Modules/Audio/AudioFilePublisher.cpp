#include "AudioFilePublisher.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QDir>

#include <utility>

namespace Audio::Internal {
    namespace {
        bool replaceFile(const QString &temporary, const QString &target,
                         const AudioFileTarget &expected) {
            QFile source(temporary);
            if (!source.open(QIODevice::ReadOnly))
                return false;
            QSaveFile destination(target);
            destination.setDirectWriteFallback(false);
            if (!destination.open(QIODevice::WriteOnly))
                return false;

            constexpr qint64 chunkSize = 1 << 20;
            while (!source.atEnd()) {
                const auto chunk = source.read(chunkSize);
                if (chunk.isEmpty() && source.error() != QFileDevice::NoError)
                    return false;
                if (destination.write(chunk) != chunk.size())
                    return false;
            }
            return AudioFileTarget::inspect(target) == expected && destination.commit();
        }
    }

    AudioFilePlan planAudioFiles(const QStringList &paths) {
        AudioFilePlan plan{.paths = paths};
        QHash<QString, QString> names;
        QHash<std::pair<quint64, quint64>, QString> identities;
        const auto checkDuplicate = [&](auto &seen, const auto &key, const QString &path) {
            const auto previous = seen.constFind(key);
            if (previous == seen.cend()) {
                seen.insert(key, path);
            } else {
                plan.duplicates.insert(*previous);
                plan.duplicates.insert(path);
            }
        };
        for (const auto &path : paths) {
            const auto target = AudioFileTarget::inspect(path);
            plan.targets.insert(path, target);
            if (target.resolvedPath.isEmpty()) {
                plan.invalidTarget = true;
                continue;
            }
            auto name = target.resolvedPath;
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
            name = name.normalized(QString::NormalizationForm_C).toCaseFolded();
#endif
            checkDuplicate(names, name, path);
            if (target.exists()) {
                plan.existing.append(path);
                checkDuplicate(identities, std::pair{target.volume, target.fileId}, path);
            }
        }
        return plan;
    }

    AudioFilePublicationResult publishAudioFiles(const PendingAudioFiles &pendingFiles,
                                                 const AudioFilePlan &plan,
                                                 const bool allowOverwrite) {
        QStringList targets = plan.paths;
        targets.sort(Qt::CaseSensitive);
        AudioFilePublicationResult result;
        // Check the whole batch before replacing even the first file.
        for (const auto &target : std::as_const(targets)) {
            const auto expected = plan.targets.value(target);
            const auto temporary = pendingFiles.value(target);
            if (!plan.valid() || pendingFiles.size() != targets.size() ||
                expected.resolvedPath.isEmpty() || (expected.exists() && !allowOverwrite) ||
                AudioFileTarget::inspect(target) != expected || !temporary.stillSameFile() ||
                !QFileInfo(temporary.resolvedPath).isReadable()) {
                result.failedTarget = target;
                break;
            }
        }
        for (const auto &target : std::as_const(targets)) {
            if (!result.failedTarget.isEmpty())
                break;
            const auto temporary = pendingFiles.value(target);
            const auto expected = plan.targets.value(target);
            const bool published =
                temporary.stillSameFile() &&
                (expected.exists() ? replaceFile(temporary.resolvedPath, target, expected)
                                   : AudioFileTarget::inspect(target) == expected &&
                                         QFile(temporary.resolvedPath).rename(target));
            if (!published) {
                result.failedTarget = target;
                break;
            }
            result.publishedTargets.append(target);
            if (expected.exists() && temporary.stillSameFile())
                QFile::remove(temporary.resolvedPath);
        }
        for (const auto &temporary : pendingFiles) {
            if (temporary.stillSameFile())
                result.remainingTemporaryFiles.append(temporary.resolvedPath);
        }
        return result;
    }
}
