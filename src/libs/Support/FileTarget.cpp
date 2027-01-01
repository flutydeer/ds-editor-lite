#include "FileTarget.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryFile>

#ifdef Q_OS_WIN
#  include <qt_windows.h>
#else
#  include <cerrno>
#  include <sys/stat.h>
#endif

namespace FileSystem {
    FileTarget FileTarget::inspect(const QString &path) {
        if (path.isEmpty())
            return {};
        const QFileInfo info(path);
        const auto parent = info.dir().canonicalPath();
        if (parent.isEmpty() || info.isSymLink() || info.isJunction())
            return {};
        FileTarget target{.resolvedPath = QDir(parent).filePath(info.fileName())};
#ifdef Q_OS_WIN
        const auto native = QDir::toNativeSeparators(path).toStdWString();
        const auto handle =
            CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return GetLastError() == ERROR_FILE_NOT_FOUND ? target : FileTarget{};
        BY_HANDLE_FILE_INFORMATION attributes{};
        const auto read = GetFileInformationByHandle(handle, &attributes);
        CloseHandle(handle);
        if (!read || (attributes.dwFileAttributes &
                      (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
            return {};
        const auto combine = [](DWORD high, DWORD low) { return (quint64(high) << 32) | low; };
        target.volume = attributes.dwVolumeSerialNumber;
        target.fileId = combine(attributes.nFileIndexHigh, attributes.nFileIndexLow);
        target.size = combine(attributes.nFileSizeHigh, attributes.nFileSizeLow);
        target.modified = combine(attributes.ftLastWriteTime.dwHighDateTime,
                                  attributes.ftLastWriteTime.dwLowDateTime);
#else
        struct stat attributes{};
        const auto encoded = QFile::encodeName(path);
        if (lstat(encoded.constData(), &attributes) != 0)
            return errno == ENOENT ? target : FileTarget{};
        if (!S_ISREG(attributes.st_mode))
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

    FileTarget FileTarget::resolve(const QString &path) {
        if (path.isEmpty())
            return {};
        const QFileInfo info(path);
        return inspect(info.isSymLink() ? info.canonicalFilePath() : path);
    }

    bool FileTarget::sameFile(const FileTarget &other) const {
        return exists() && other.exists() && volume == other.volume && fileId == other.fileId;
    }

    bool FileTarget::stillSameFile() const {
        return sameFile(inspect(resolvedPath));
    }

    QString FileTarget::identity() const {
        return exists() ? QString::number(volume, 16) + u':' + QString::number(fileId, 16)
                        : QString{};
    }

    qint64 FileTarget::modifiedMs() const {
#ifdef Q_OS_WIN
        // FILETIME counts 100 ns intervals since 1601, UTC.
        return static_cast<qint64>(modified / 10000) - 11644473600000LL;
#else
        return static_cast<qint64>(modified / 1000000);
#endif
    }

    bool FileVersion::known() const {
        return !target.resolvedPath.isEmpty() && (!target.exists() || !sha256.isEmpty());
    }

    bool FileVersion::matches(const FileVersion &other) const {
        if (!known() || !other.known())
            return false;
        if (!target.exists())
            return !other.target.exists() && target.resolvedPath == other.target.resolvedPath;
        return target.sameFile(other.target) && target.size == other.target.size &&
               sha256 == other.sha256;
    }

    FileVersion FileVersion::read(const QString &path) {
        const auto target = FileTarget::resolve(path);
        if (!target.exists())
            return {target, {}};
        QFile file(target.resolvedPath);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) ||
            file.error() != QFileDevice::NoError || FileTarget::resolve(path) != target)
            return {};
        return {target, hash.result()};
    }

    FileVersion FileVersion::fromBytes(const FileTarget &target, QByteArrayView bytes) {
        if (target.size != bytes.size())
            return {};
        return {target, QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)};
    }

    Publication publish(const QString &path, const QByteArray &bytes, QString &error,
                        const std::optional<FileVersion> &expected) {
        const auto write = [&](QFileDevice &file) {
            return file.write(bytes) == bytes.size() && file.flush();
        };
        // Stage next to the approved destination. Recheck the user-facing path, which may be
        // an alias that was redirected while the data was being prepared.
        if (expected && !expected->known())
            return Publication::Changed;
        const auto &destination = expected ? expected->target.resolvedPath : path;
        if (expected && !expected->target.exists()) {
            QTemporaryFile staging(
                QFileInfo(destination).absoluteDir().filePath(QStringLiteral(".save-XXXXXX")));
            if (!staging.open() || !write(staging)) {
                error = staging.errorString();
                return Publication::Failed;
            }
            if (!expected->matches(FileVersion::read(path)))
                return Publication::Changed;
            if (!staging.rename(destination)) {
                error = staging.errorString();
                return QFileInfo::exists(destination) ? Publication::Changed : Publication::Failed;
            }
            staging.setAutoRemove(false);
            return Publication::Saved;
        }

        QSaveFile file(destination);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || !write(file)) {
            error = file.errorString();
            return Publication::Failed;
        }
        if (expected && !expected->matches(FileVersion::read(path)))
            return Publication::Changed;
        if (!file.commit()) {
            error = file.errorString();
            return Publication::Failed;
        }
        return Publication::Saved;
    }
}
