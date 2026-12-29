#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace FileSystem {
    struct FileTarget {
        QString resolvedPath;
        quint64 volume = 0;
        quint64 fileId = 0;
        qint64 size = -1;
        quint64 modified = 0;

        // Inspection rejects links at the leaf. Callers that follow links resolve them first.
        [[nodiscard]] static FileTarget inspect(const QString &path);
        [[nodiscard]] static FileTarget resolve(const QString &path);

        [[nodiscard]] bool exists() const {
            return size >= 0;
        }

        [[nodiscard]] bool sameFile(const FileTarget &other) const;
        [[nodiscard]] bool stillSameFile() const;
        [[nodiscard]] QString identity() const;
        [[nodiscard]] qint64 modifiedMs() const;
        friend bool operator==(const FileTarget &, const FileTarget &) = default;
    };

    struct FileVersion {
        FileTarget target;
        QByteArray sha256;

        // An unavailable target has no resolved path. A known absent file has a path but no ID.
        [[nodiscard]] bool known() const;
        [[nodiscard]] bool matches(const FileVersion &other) const;
        [[nodiscard]] static FileVersion read(const QString &path);
        [[nodiscard]] static FileVersion fromBytes(const FileTarget &target, QByteArrayView bytes);
    };

    enum class Publication { Saved, Changed, Failed };

    // A supplied version guards the final publication. A known absent file must be created
    // without replacing any file that appeared while the data was being prepared.
    [[nodiscard]] Publication publish(const QString &path, const QByteArray &bytes, QString &error,
                                      const std::optional<FileVersion> &expected = {});
}
