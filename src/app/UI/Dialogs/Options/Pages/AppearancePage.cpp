#include "AppearancePage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GraphicsBackend.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include <lite/GUI/Theme/ThemeIds.h>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QLocale>

AppearancePage::AppearancePage(AppOptionsDialog *host)
    : OptionPageModel(host, AppOptionsGlobal::Appearance),
      m_fontFamilies(QFontDatabase::families()) {
    m_fontFamilies.removeAll(QStringLiteral("System"));
    const auto arguments = StartupArguments::parseApplicationArguments();
    if (arguments.isValid())
        m_commandLineBackend = arguments.graphicsBackend;
}

bool AppearancePage::graphicsBackendLocked() const {
    return m_commandLineBackend || AppEnvironment::hasGraphicsBackendEnvironment();
}

OptionValues AppearancePage::values() const {
    const auto *value = appOptions->appearance();
    const auto &active = GraphicsBackends::choiceFor(AppEnvironment::graphicsBackend(*m_host));
    const bool locked = graphicsBackendLocked();
    const auto backend = locked ? m_commandLineBackend.value_or(active.backend)
                                : value->graphicsBackend;
    const auto help = m_commandLineBackend
                          ? tr("Using %1. Locked by --graphics-backend.")
                      : locked ? tr("Using %1. Locked by Qt environment variables.")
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

OptionValues AppearancePage::choices() const {
    const QVariantList themes{choice(tr("System"), ThemeIds::systemThemePreferenceId()),
                              choice(tr("Light"), ThemeIds::lightThemePreferenceId()),
                              choice(tr("Dark"), ThemeIds::darkThemePreferenceId())};
    QVariantList fonts{choice(tr("Default"), QString())};
    fonts.reserve(m_fontFamilies.size() + 1);
    for (const auto &family : m_fontFamilies)
        fonts.append(choice(family, family));
    QVariantList backends;
    for (const auto &backend : GraphicsBackends::choices)
        backends.append(choice(tr(backend.label), backend.id.toString()));
    return {
        {Key::Theme, themes},
        {Key::Font, fonts},
        {Key::GraphicsBackend, backends}
    };
}

bool AppearancePage::commit(Setting::Key key, const QVariant &value) {
    if (key == Key::GraphicsBackend && graphicsBackendLocked())
        return false;
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime) {
        emit valuesChanged();
        emit writeFailed(
            QCoreApplication::translate("AppOptionsDialog", "Options"),
            QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."), false);
        return false;
    }
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot) {
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"),
                         snapshot.getError().message, false);
        return false;
    }
    auto settings = snapshot.get().appearance;
    if (key == Key::Theme) {
        const auto result = runtime->settings().updateTheme({}, {.themeId = value.toString()});
        emit valuesChanged();
        if (!result)
            emit writeFailed(tr("Theme switch failed"), result.getError().message, true);
        return bool(result);
    }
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
        if (!valid) {
            emit valuesChanged();
            emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"),
                             tr("Enter a valid duration scale."), false);
            return false;
        }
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
    const auto result = runtime->settings().updateAppearance({}, settings);
    emit valuesChanged();
    if (!result) {
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"),
                         result.getError().message, false);
        return false;
    }
    const auto &previous = snapshot.get().appearance;
    if (settings.useNativeFrame != previous.useNativeFrame ||
        settings.graphicsBackend != previous.graphicsBackend) {
        RestartDialog::showPrompt(tr("The settings will take effect after restarting the "
                                     "app. Do you want to restart now?"), m_host);
    }
    return true;
}
