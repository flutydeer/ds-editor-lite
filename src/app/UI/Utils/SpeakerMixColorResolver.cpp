#include "SpeakerMixColorResolver.h"

#include "AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>

namespace SpeakerMixColorResolver {
    int colorIndexForSpeaker(const QString &speakerId, const QList<SpeakerInfo> &referenceSpeakers,
                             const int fallbackIndex) {
        for (int i = 0; i < referenceSpeakers.size(); ++i) {
            if (referenceSpeakers[i].id() == speakerId)
                return i;
        }
        return fallbackIndex;
    }

    SpeakerMixColorSet colorsForSpeaker(const QString &speakerId,
                                        const QList<SpeakerInfo> &referenceSpeakers,
                                        const int fallbackIndex) {
        const int index = colorIndexForSpeaker(speakerId, referenceSpeakers, fallbackIndex);
        const auto *theme = ThemeManager::instance();
        return {AppColorPalette::instance()->baseColor(index),
                theme->semanticColor(ThemeKey::speakerMixPlotFill(index)),
                theme->semanticColor(ThemeKey::speakerMixPlotLine(index))};
    }
}
