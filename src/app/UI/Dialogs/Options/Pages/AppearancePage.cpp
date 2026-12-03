#include "AppearancePage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include <lite/GUI/Theme/ThemeIds.h>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLocale>
#include <QWidget>
#include <algorithm>

namespace {
    QVariantMap choice(const QString &text, const QString &value) {
        return {
            {"text",  text },
            {"value", value}
        };
    }
}

AppearancePage::AppearancePage(QWidget *host)
    : QObject(host), m_host(host), m_fontFamilies(QFontDatabase::families()) {
    m_fontFamilies.removeAll(QStringLiteral("System"));
    connect(appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
        if (option == AppOptionsGlobal::Appearance || option == AppOptionsGlobal::All)
            emit valuesChanged();
    });
}

QVariantMap AppearancePage::values() const {
    const auto *value = appOptions->appearance();
    return {
        {"theme",       value->themeId                                                                },
        {"font",        m_fontFamilies.contains(value->uiFontFamily) ? value->uiFontFamily : QString()},
        {"nativeFrame", value->useNativeFrame                                                         },
        {"animation",   value->animationEnabled                                                       },
        {"duration",    QLocale().toString(value->animationTimeScale)                                 },
        {"ghost",       value->showGhostNotes                                                         },
        {"time",        value->showTimeLane                                                           },
        {"tempo",       value->showTempoLane                                                          },
        {"meter",       value->showTimeSignatureLane                                                  }
    };
}

QVariantMap AppearancePage::choices() const {
    const QVariantList themes{choice(tr("System"), ThemeIds::systemThemePreferenceId()),
                              choice(tr("Light"), ThemeIds::lightThemePreferenceId()),
                              choice(tr("Dark"), ThemeIds::darkThemePreferenceId())};
    QVariantList fonts{choice(tr("Default"), {})};
    fonts.reserve(m_fontFamilies.size() + 1);
    for (const auto &family : m_fontFamilies)
        fonts.append(choice(family, family));
    return {
        {"theme", themes},
        {"font",  fonts }
    };
}

int AppearancePage::choiceWidth(const QString &key) const {
    const auto entries = key == QStringLiteral("font")
                             ? m_fontFamilies + QStringList{tr("Default")}
                             : QStringList{tr("System"), tr("Light"), tr("Dark")};
    const QFontMetrics metrics(m_host->font());
    int widest = 0;
    for (const auto &entry : entries)
        widest = std::max(widest, metrics.boundingRect(entry).width());
    return widest + 48;
}

bool AppearancePage::commit(const QString &key, const QVariant &value) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime) {
        emit valuesChanged();
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"),
                         QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."), false);
        return false;
    }
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot) {
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"), snapshot.getError().message, false);
        return false;
    }
    auto settings = snapshot.get().appearance;
    if (key == QStringLiteral("theme")) {
        const auto result = runtime->settings().updateTheme({}, {.themeId = value.toString()});
        emit valuesChanged();
        if (!result)
            emit writeFailed(tr("Theme switch failed"), result.getError().message, true);
        return bool(result);
    }
    if (key == QStringLiteral("font"))
        settings.uiFontFamily = value.toString();
    else if (key == QStringLiteral("nativeFrame"))
        settings.useNativeFrame = value.toBool();
    else if (key == QStringLiteral("animation"))
        settings.animationEnabled = value.toBool();
    else if (key == QStringLiteral("duration")) {
        bool valid = false;
        settings.animationTimeScale = QLocale().toDouble(value.toString(), &valid);
        if (!valid) {
            emit valuesChanged();
            emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"), tr("Enter a valid duration scale."), false);
            return false;
        }
    } else if (key == QStringLiteral("ghost"))
        settings.showGhostNotes = value.toBool();
    else if (key == QStringLiteral("time"))
        settings.showTimeLane = value.toBool();
    else if (key == QStringLiteral("tempo"))
        settings.showTempoLane = value.toBool();
    else if (key == QStringLiteral("meter"))
        settings.showTimeSignatureLane = value.toBool();
    else
        return false;
    const auto result = runtime->settings().updateAppearance({}, settings);
    emit valuesChanged();
    if (!result) {
        emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"), result.getError().message, false);
        return false;
    }
    if (key == QStringLiteral("nativeFrame") &&
        settings.useNativeFrame != snapshot.get().appearance.useNativeFrame) {
        auto *prompt = new RestartDialog(tr("The settings will take effect after restarting the "
                                            "app. Do you want to restart now?"),
                                         true, m_host);
        prompt->show();
    }
    return true;
}
