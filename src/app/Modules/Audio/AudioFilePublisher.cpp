#include "AudioFilePublisher.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QDir>

#include <utility>

#ifdef Q_OS_WIN
#  include <qt_windows.h>
#else
#  include <sys/stat.h>
#endif

namespace Audio::Internal {
    // Read identity and native modification time without scanning audio on the UI thread.
    AudioFileTarget AudioFileTarget::inspect(const QString &path) {
        if (path.isEmpty())
            return {};
        const QFileInfo info(path);
        const auto parent = info.dir().canonicalPath();
        if (parent.isEmpty() || info.isSymLink() || info.isJunction())
            return {};
        AudioFileTarget target{.resolvedPath = QDir(parent).filePath(info.fileName())};
        if (!info.exists())
            return target;
        if (!info.isFile())
            return {};
#ifdef Q_OS_WIN
        const auto native = QDir::toNativeSeparators(path).toStdWString();
        const auto handle =
            CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return {};
        BY_HANDLE_FILE_INFORMATION attributes{};
        const auto read = GetFileInformationByHandle(handle, &attributes);
        CloseHandle(handle);
        if (!read || (attributes.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return {};
        const auto combine = [](DWORD high, DWORD low) { return (quint64(high) << 32) | low; };
        target.volume = attributes.dwVolumeSerialNumber;
        target.fileId = combine(attributes.nFileIndexHigh, attributes.nFileIndexLow);
        target.size = combine(attributes.nFileSizeHigh, attributes.nFileSizeLow);
        target.modified = combine(attributes.ftLastWriteTime.dwHighDateTime,
                                  attributes.ftLastWriteTime.dwLowDateTime);
#else
        struct stat attributes{};
        if (lstat(QFile::encodeName(path).constData(), &attributes) != 0 ||
            !S_ISREG(attributes.st_mode))
            return {};
        target.volume = attributes.st_dev;
        target.fileId = attributes.st_ino;
        target.size = attributes.st_size;
#  ifdef Q_OS_MACOS
        const auto time = attributes.st_mtimespec;
#  else
        const auto time = attributes.st_mtim;
#  endif
        target.modified = quint64(time.tv_sec) * 1000000000 + time.tv_nsec;
#endif
        return target;
    }

    bool AudioFileTarget::stillSameFile() const {
        const auto current = inspect(resolvedPath);
        return exists() && current.exists() && volume == current.volume && fileId == current.fileId;
    }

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
