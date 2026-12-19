#include "AppearancePage.h"

#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GraphicsBackend.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <lite/GUI/Theme/ThemeIds.h>
#include <QFontDatabase>
#include <QLocale>

AppearancePage::AppearancePage(AppOptionsDialog *host,
                               const AppEnvironment::GraphicsBackendOverrides &graphics)
    : OptionPageModel(host, AppOptionsGlobal::Appearance),
      m_fontFamilies(QFontDatabase::families()), m_graphics(graphics) {
    m_fontFamilies.removeAll(QStringLiteral("System"));
}

OptionValues AppearancePage::values() const {
    const auto *value = appOptions->appearance();
    const auto &active = GraphicsBackends::choiceFor(AppEnvironment::graphicsBackend(*m_host));
    const bool locked = m_graphics.locked();
    const auto backend = m_graphics.effective(value->graphicsBackend, active.backend);
    const auto help = m_graphics.commandLine ? tr("Using %1. Locked by --graphics-backend.")
                      : locked               ? tr("Using %1. Locked by Qt environment variables.")
                                             : tr("Using %1. Restart to apply changes.");
    return {
        {Key::Theme, value->themeId},
        {Key::Font, m_fontFamilies.contains(value->uiFontFamily) ? value->uiFontFamily : QString()},
        {Key::NativeFrame, value->useNativeFrame},
        {Key::GraphicsBackend, GraphicsBackends::id(backend)},
        {Key::GraphicsBackendEditable, !locked},
        {Key::GraphicsBackendHelp, help.arg(tr(active.label))},
        {Key::Animation, value->animationEnabled},
        {Key::Duration, QLocale().toString(value->animationTimeScale)},
        {Key::Ghost, value->showGhostNotes},
        {Key::Time, value->showTimeLane},
        {Key::Tempo, value->showTempoLane},
        {Key::Meter, value->showTimeSignatureLane}
    };
}

OptionChoices AppearancePage::choices() const {
    const OptionChoiceList themes{choice(tr("System"), ThemeIds::systemThemePreferenceId()),
                                  choice(tr("Light"), ThemeIds::lightThemePreferenceId()),
                                  choice(tr("Dark"), ThemeIds::darkThemePreferenceId())};
    OptionChoiceList fonts{choice(tr("Default"), QString())};
    fonts.reserve(m_fontFamilies.size() + 1);
    for (const auto &family : m_fontFamilies)
        fonts.append(choice(family, family));
    OptionChoiceList backends;
    for (const auto &backend : GraphicsBackends::choices)
        backends.append(choice(tr(backend.label), backend.id.toString()));
    return {
        {Key::Theme, themes},
        {Key::Font, fonts},
        {Key::GraphicsBackend, backends}
    };
}

bool AppearancePage::commit(Setting::Key key, const QVariant &value) {
    if (key == Key::GraphicsBackend && m_graphics.locked())
        return false;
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
    } else if (key == Key::Ghost)
        settings.showGhostNotes = value.toBool();
    else if (key == Key::Time)
        settings.showTimeLane = value.toBool();
    else if (key == Key::Tempo)
        settings.showTempoLane = value.toBool();
    else if (key == Key::Meter)
        settings.showTimeSignatureLane = value.toBool();
    else
        return false;
    const auto result = edit->facade.updateAppearance({}, settings);
    if (!result)
        return fail(result.getError().message);
    emit valuesChanged();
    if (settings.useNativeFrame != previous.useNativeFrame ||
        settings.graphicsBackend != previous.graphicsBackend) {
        RestartDialog::showPrompt(tr("The settings will take effect after restarting the "
                                     "app. Do you want to restart now?"), m_host);
    }
    return true;
}
