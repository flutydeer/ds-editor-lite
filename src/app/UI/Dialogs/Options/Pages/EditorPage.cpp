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
        {Key::NotePreview,     general->previewNotesWhileEditing                               },
        {Key::Ghost,           appearance->showGhostNotes                                       },
        {Key::Time,            appearance->showTimeLane                                         },
        {Key::Tempo,           appearance->showTempoLane                                        },
        {Key::Meter,           appearance->showTimeSignatureLane                                },
        {Key::PageTurnAnimation, int(appearance->autoPageTurnAnimation)                         },
        {Key::PageTurnRatio,   appearance->autoPageTurnRatioPercent                             },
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
    const OptionChoiceList pageTurnAnimations{
        choice(tr("No animation"), int(AppOptionsGlobal::AutoPageTurnAnimation::Instant)),
        choice(tr("Page turn"), int(AppOptionsGlobal::AutoPageTurnAnimation::Flip)),
        choice(tr("Page turn + scroll"),
               int(AppOptionsGlobal::AutoPageTurnAnimation::FlipAndScroll))};
    const OptionChoiceList pageTurnRatios{
        choice(QStringLiteral("80%"), 80),
        choice(QStringLiteral("90%"), 90),
        choice(QStringLiteral("100%"), 100)};
    return {
        {Key::PageTurnAnimation, pageTurnAnimations},
        {Key::PageTurnRatio, pageTurnRatios},
        {Key::SingingLanguage, languages},
    };
}

bool EditorPage::commit(Setting::Key key, const QVariant &value) {
    const auto edit = readSettings();
    if (!edit)
        return false;
    if (key == Key::Ghost || key == Key::Time || key == Key::Tempo || key == Key::Meter ||
        key == Key::PageTurnAnimation || key == Key::PageTurnRatio) {
        auto settings = edit->original.appearance;
        if (key == Key::Ghost)
            settings.showGhostNotes = value.toBool();
        else if (key == Key::Time)
            settings.showTimeLane = value.toBool();
        else if (key == Key::Tempo)
            settings.showTempoLane = value.toBool();
        else if (key == Key::Meter)
            settings.showTimeSignatureLane = value.toBool();
        else if (key == Key::PageTurnAnimation) {
            const auto animation =
                static_cast<AppOptionsGlobal::AutoPageTurnAnimation>(value.toInt());
            settings.autoPageTurnAnimation = animation;
        } else if (value.toInt() == 80 || value.toInt() == 90 || value.toInt() == 100)
            settings.autoPageTurnRatioPercent = value.toInt();
        else
            return false;
        const auto result = edit->facade.updateAppearance({}, settings);
        if (!result)
            return fail(result.getError().message);
        emit valuesChanged();
        return true;
    }
    if (key == Key::SingingLanguage || key == Key::Lyric || key == Key::NotePreview ||
        key == Key::FingerDraw) {
        auto general = edit->original.general;
        if (key == Key::SingingLanguage)
            general.defaultSingingLanguage = value.toString();
        else if (key == Key::Lyric)
            general.defaultLyrics[general.defaultSingingLanguage] = value.toString();
        else if (key == Key::NotePreview)
            general.previewNotesWhileEditing = value.toBool();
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
