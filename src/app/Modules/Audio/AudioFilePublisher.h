#ifndef AUDIO_AUDIOFILEPUBLISHER_H
#define AUDIO_AUDIOFILEPUBLISHER_H

#include <QHash>
#include <QStringList>
#include <QSet>

namespace Audio::Internal {

    struct AudioFileTarget {
        QString resolvedPath;
        quint64 volume = 0;
        quint64 fileId = 0;
        qint64 size = -1;
        quint64 modified = 0;

        [[nodiscard]] static AudioFileTarget inspect(const QString &path);

        [[nodiscard]] bool exists() const {
            return size >= 0;
        }

        [[nodiscard]] bool stillSameFile() const;
        friend bool operator==(const AudioFileTarget &, const AudioFileTarget &) = default;
    };

    struct AudioFilePlan {
        QStringList paths;
        QHash<QString, AudioFileTarget> targets;
        QStringList existing;
        QSet<QString> duplicates;
        bool invalidTarget = false;

        [[nodiscard]] bool valid() const {
            return !paths.isEmpty() && duplicates.isEmpty() && !invalidTarget;
        }

        friend bool operator==(const AudioFilePlan &, const AudioFilePlan &) = default;
    };

    [[nodiscard]] AudioFilePlan planAudioFiles(const QStringList &paths);

    using PendingAudioFiles = QHash<QString, AudioFileTarget>;

    struct AudioFilePublicationResult {
        QString failedTarget;
        QStringList publishedTargets;
        QStringList remainingTemporaryFiles;

        [[nodiscard]] bool succeeded() const {
            return failedTarget.isEmpty() && !publishedTargets.isEmpty();
        }
    };

    [[nodiscard]] AudioFilePublicationResult
        publishAudioFiles(const PendingAudioFiles &pendingFiles, const AudioFilePlan &plan,
                          bool allowOverwrite);
}

#endif // AUDIO_AUDIOFILEPUBLISHER_H
