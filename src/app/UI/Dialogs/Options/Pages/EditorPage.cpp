#include "EditorPage.h"

#include "Global/AppGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "Utils/LanguageDisplayUtils.h"

EditorPage::EditorPage(AppOptionsDialog *host)
    : OptionPageModel(host, {AppOptionsGlobal::General, AppOptionsGlobal::Appearance}) {
}

OptionValues EditorPage::values() const {
    const auto *general = appOptions->general();
    const auto *appearance = appOptions->appearance();
    return {
        {Key::Ghost,           appearance->showGhostNotes                                       },
        {Key::Time,            appearance->showTimeLane                                         },
        {Key::Tempo,           appearance->showTempoLane                                        },
        {Key::Meter,           appearance->showTimeSignatureLane                                },
        {Key::SingingLanguage, general->defaultSingingLanguage                                  },
        {Key::Lyric,           general->defaultLyricForLanguage(general->defaultSingingLanguage)},
        {Key::FingerDraw,      general->drawParamWithFinger                                     }
    };
}

OptionChoices EditorPage::choices() const {
    OptionChoiceList languages;
    const auto current = appOptions->general()->defaultSingingLanguage;
    for (const auto &id : AppGlobal::languageNames)
        languages.append(choice(LanguageDisplayUtils::displayName(id), id));
    if (!current.isEmpty() && !AppGlobal::languageNames.contains(current))
        languages.append(choice(current, current));
    return {
        {Key::SingingLanguage, languages}
    };
}

bool EditorPage::commit(Setting::Key key, const QVariant &value) {
    const auto edit = readSettings();
    if (!edit)
        return false;
    if (key == Key::Ghost || key == Key::Time || key == Key::Tempo || key == Key::Meter) {
        auto settings = edit->original.appearance;
        if (key == Key::Ghost)
            settings.showGhostNotes = value.toBool();
        else if (key == Key::Time)
            settings.showTimeLane = value.toBool();
        else if (key == Key::Tempo)
            settings.showTempoLane = value.toBool();
        else
            settings.showTimeSignatureLane = value.toBool();
        const auto result = edit->facade.updateAppearance({}, settings);
        if (!result)
            return fail(result.getError().message);
        emit valuesChanged();
        return true;
    }
    if (key == Key::SingingLanguage || key == Key::Lyric || key == Key::FingerDraw) {
        auto general = edit->original.general;
        if (key == Key::SingingLanguage)
            general.defaultSingingLanguage = value.toString();
        else if (key == Key::Lyric)
            general.defaultLyrics[general.defaultSingingLanguage] = value.toString();
        else
            general.drawParamWithFinger = value.toBool();
        const auto result = edit->facade.updateGeneral({}, general);
        if (!result)
            return fail(result.getError().message);
        emit valuesChanged();
        return true;
    }
    return false;
}
