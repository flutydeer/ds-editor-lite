#include "GeneralPage.h"

#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GraphicsBackend.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include <QFontDatabase>
#include <QCoreApplication>
#include <QLocale>
#include <QTimer>

using AppOptionsGlobal::ProjectWindowMode;

GeneralPage::GeneralPage(AppOptionsDialog *host,
                         const AppEnvironment::GraphicsBackendOverrides &graphics)
    : OptionPageModel(host, {AppOptionsGlobal::General, AppOptionsGlobal::Appearance}),
      m_fontFamilies(QFontDatabase::families()), m_graphics(graphics) {
    m_fontFamilies.removeAll(QStringLiteral("System"));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const QString &) { emit themePreviewsChanged(); });
}

OptionValues GeneralPage::values() const {
    const auto *general = appOptions->general();
    const auto *appearance = appOptions->appearance();
    const auto &active = GraphicsBackends::choiceFor(AppEnvironment::graphicsBackend(*m_host));
    const bool locked = m_graphics.locked();
    const auto backend = m_graphics.effective(appearance->graphicsBackend, active.backend);
    const auto help = m_graphics.commandLine ? tr("Using %1. Locked by --graphics-backend.")
                      : locked               ? tr("Using %1. Locked by Qt environment variables.")
                                             : tr("Using %1. Try software rendering if the display "
                                                  "looks wrong.");
    return {
        {Key::UiLanguage, general->uiLanguage},
        {Key::ProjectWindow, int(general->projectWindowMode)},
        {Key::Theme, appearance->themeId},
        {Key::ThemeMode, appearance->themeMode},
        {Key::Font,
         m_fontFamilies.contains(appearance->uiFontFamily) ? appearance->uiFontFamily : QString()},
        {Key::NativeFrame, appearance->useNativeFrame},
        {Key::GraphicsBackend, GraphicsBackends::id(backend)},
        {Key::GraphicsBackendEditable, !locked},
        {Key::GraphicsBackendHelp,
         help.arg(QCoreApplication::translate("AppearancePage", active.label))},
        {Key::Animation, appearance->animationEnabled},
        {Key::Duration, QLocale().toString(appearance->animationTimeScale)},
        {Key::DspxParamSemantics, int(general->dspxParamSemantics)},
        {Key::DspxParamAutoDetect, general->dspxParamAutoDetect}
    };
}

QVariantList GeneralPage::themePreviews() const {
    const auto colorType = ThemeManager::instance()->colorType();
    QVariantList previews;
    for (const auto &family : ThemeLoader::themeFamilies()) {
        QStringList ordered;
        for (const auto &variant : family.variants) {
            if (variant.colorType == colorType && !ordered.contains(variant.id))
                ordered.append(variant.id);
        }
        for (const auto &variant : family.variants) {
            if (!ordered.contains(variant.id))
                ordered.append(variant.id);
        }
        for (const auto &variantId : ordered) {
            const auto definition = ThemeLoader::load(family.id, variantId);
            if (!definition)
                continue;
            const auto color = [&definition](const char *token) {
                return definition->semanticColors.value(QString::fromLatin1(token));
            };
            QVariantMap preview;
            preview.insert(QStringLiteral("id"), family.id);
            preview.insert(QStringLiteral("name"), family.name);
            preview.insert(QStringLiteral("window"), color("surface.window"));
            preview.insert(QStringLiteral("panel"), color("surface.panel"));
            preview.insert(QStringLiteral("primary"), color("text.primary"));
            preview.insert(QStringLiteral("secondary"), color("text.secondary"));
            preview.insert(QStringLiteral("listSelection"), color("list.selection.fill"));
            preview.insert(QStringLiteral("listForeground"), color("list.selection.foreground"));
            preview.insert(QStringLiteral("switchOn"), color("switch.trackOn"));
            preview.insert(QStringLiteral("switchThumb"), color("switch.thumbOn"));
            preview.insert(QStringLiteral("primaryFill"), color("button.primary.fill"));
            preview.insert(QStringLiteral("border"), color("control.border.default"));
            previews.append(preview);
            break;
        }
    }
    return previews;
}

OptionChoices GeneralPage::choices() const {
    const OptionChoiceList uiLanguages{
        choice(tr("Auto Detect"), UiLanguageManager::System),
        choice(QStringLiteral("English"), UiLanguageManager::English),
        choice(QStringLiteral("简体中文"), UiLanguageManager::SimplifiedChinese)};
    const OptionChoiceList projectModes{
        choice(tr("Always Ask"), int(ProjectWindowMode::Ask)),
        choice(tr("Current Window"), int(ProjectWindowMode::CurrentWindow)),
        choice(tr("New Window"), int(ProjectWindowMode::NewWindow))};
    OptionChoiceList themes;
    bool configuredThemeListed = false;
    for (const auto &family : ThemeLoader::themeFamilies()) {
        themes.append(choice(family.name, family.id));
        if (family.id == appOptions->appearance()->themeId)
            configuredThemeListed = true;
    }
    if (!configuredThemeListed && !appOptions->appearance()->themeId.isEmpty())
        themes.prepend(choice(appOptions->appearance()->themeId,
                              appOptions->appearance()->themeId));
    const OptionChoiceList themeModes{choice(tr("System"), ThemeIds::systemModeId()),
                                      choice(tr("Light"), ThemeIds::lightModeId()),
                                      choice(tr("Dark"), ThemeIds::darkModeId())};
    OptionChoiceList fonts{choice(tr("Default"), QString())};
    fonts.reserve(m_fontFamilies.size() + 1);
    for (const auto &family : m_fontFamilies)
        fonts.append(choice(family, family));
    OptionChoiceList backends;
    for (const auto &backend : GraphicsBackends::choices)
        backends.append(choice(QCoreApplication::translate("AppearancePage", backend.label),
                               backend.id.toString()));
    const OptionChoiceList dspxParamSemantics{
        choice(tr("Compatible"), int(DspxParamSemantics::Compatible)),
        choice(tr("Standard"), int(DspxParamSemantics::Standard))};
    return {
        {Key::UiLanguage,      uiLanguages },
        {Key::ProjectWindow,   projectModes},
        {Key::Theme,           themes      },
        {Key::ThemeMode,       themeModes  },
        {Key::Font,            fonts       },
        {Key::GraphicsBackend, backends    },
        {Key::DspxParamSemantics, dspxParamSemantics}
    };
}

bool GeneralPage::commit(Setting::Key key, const QVariant &value) {
    if (key == Key::Theme) {
        auto *facade = settingsFacade();
        if (!facade)
            return false;
        const auto result = facade->updateTheme({}, {.themeId = value.toString()});
        if (!result)
            return fail(result.getError().message, tr("Theme switch failed"));
        emit valuesChanged();
        return true;
    }
    if (key == Key::ThemeMode) {
        auto *facade = settingsFacade();
        if (!facade)
            return false;
        const auto result = facade->updateTheme({}, {.themeMode = value.toString()});
        if (!result)
            return fail(result.getError().message, tr("Theme switch failed"));
        emit valuesChanged();
        return true;
    }
    if (key == Key::UiLanguage || key == Key::ProjectWindow ||
        key == Key::DspxParamSemantics || key == Key::DspxParamAutoDetect)
        return applyGeneral(key, value);
    return applyAppearance(key, value);
}

bool GeneralPage::applyGeneral(Setting::Key key, const QVariant &value) {
    const auto edit = readSettings();
    if (!edit)
        return false;
    auto general = edit->original.general;
    if (key == Key::UiLanguage)
        general.uiLanguage = value.toString();
    else if (key == Key::ProjectWindow)
        general.projectWindowMode = static_cast<ProjectWindowMode>(value.toInt());
    else if (key == Key::DspxParamSemantics) {
        const auto semantics = static_cast<DspxParamSemantics>(value.toInt());
        if (semantics != DspxParamSemantics::Compatible &&
            semantics != DspxParamSemantics::Standard)
            return fail(tr("Unsupported DSPX parameter value semantics."));
        general.dspxParamSemantics = semantics;
    } else if (key == Key::DspxParamAutoDetect)
        general.dspxParamAutoDetect = value.toBool();
    else
        return false;
    const auto result = edit->facade.updateGeneral({}, general);
    if (!result)
        return fail(result.getError().message);
    if (key == Key::UiLanguage && general.uiLanguage != edit->original.general.uiLanguage) {
        if (auto *manager = UiLanguageManager::instance())
            QTimer::singleShot(0, manager, [manager] {
                manager->setPreference(appOptions->general()->uiLanguage);
            });
    }
    emit valuesChanged();
    return true;
}

bool GeneralPage::applyAppearance(Setting::Key key, const QVariant &value) {
    if (key == Key::GraphicsBackend && m_graphics.locked())
        return false;
    const auto edit = readSettings();
    if (!edit)
        return false;
    const auto &previous = edit->original.appearance;
    auto settings = previous;
    if (key == Key::Font)
        settings.uiFontFamily = value.toString();
    else if (key == Key::NativeFrame)
        settings.useNativeFrame = value.toBool();
    else if (key == Key::GraphicsBackend) {
        const auto backend = GraphicsBackends::fromId(value.toString());
        if (!backend)
            return fail(tr("Unsupported graphics backend."));
        settings.graphicsBackend = *backend;
    } else if (key == Key::Animation)
        settings.animationEnabled = value.toBool();
    else if (key == Key::Duration) {
        bool valid = false;
        settings.animationTimeScale = QLocale().toDouble(value.toString(), &valid);
        if (!valid)
            return fail(tr("Enter a valid duration scale."));
    } else
        return false;
    const auto result = edit->facade.updateAppearance({}, settings);
    if (!result)
        return fail(result.getError().message);
    emit valuesChanged();
    if (settings.useNativeFrame != previous.useNativeFrame ||
        settings.graphicsBackend != previous.graphicsBackend) {
        RestartDialog::showPrompt(tr("The settings will take effect after restarting the "
                                     "app. Do you want to restart now?"),
                                  m_host);
    }
    return true;
}
