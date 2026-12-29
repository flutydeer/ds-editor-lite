#ifndef AUDIO_AUDIOFILEPUBLISHER_H
#define AUDIO_AUDIOFILEPUBLISHER_H

#include <QHash>
#include <QStringList>
#include <QSet>
#include <lite/Support/FileTarget.h>

namespace Audio::Internal {

    using AudioFileTarget = FileSystem::FileTarget;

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
