#pragma once

#include "ProjectAutomationDtos.h"

#include <QHash>

namespace Automation {
    // A command uses one effective singer. Reuse its rules across the notes in a batch.
    class PhonemeResolver {
    public:
        explicit PhonemeResolver(const SingingClip &clip);
        [[nodiscard]] std::optional<AutomationError> resolve(Phonemes &phonemes,
                                                             PhonemeInputMode mode,
                                                             const QString &noteLanguage,
                                                             const QString &path);

    private:
        struct Marker;
        std::shared_ptr<Marker> markerFor(const QString &language);

        const SingingClip &m_clip;
        QHash<QString, std::shared_ptr<Marker>> m_markers;
    };
}
