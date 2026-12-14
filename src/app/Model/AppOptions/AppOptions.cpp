#define CLASS_NAME "AppOptions"

#include "AppOptions.h"

#include "Bootstrap/SingleInstanceIdentity.h"

#include <lite/Support/JsonUtils.h>
#include <lite/Support/Log.h>

#include <QDir>
#include <QFileInfo>

namespace {
    QString settingsPath() {
        return QDir(SingleInstanceIdentity::defaultDataDirectory())
            .absoluteFilePath(QStringLiteral("appConfig.json"));
    }
}

AppOptionsGlobal::GraphicsBackend AppOptions::savedGraphicsBackend() {
    // Secondary instances may show a Quick handoff dialog but must never write preferences.
    AppearanceOption appearance;
    QJsonObject config;
    const auto path = settingsPath();
    if (QFile::exists(path) && JsonUtils::load(path, config))
        appearance.load(config.value(appearance.key()).toObject());
    return appearance.graphicsBackend;
}

AppOptions::AppOptions(QObject *parent) : QObject(parent), m_configPath(settingsPath()) {
    const QDir configDir = QFileInfo(m_configPath).dir();
    if (!configDir.exists()) {
        if (configDir.mkpath("."))
            Log::d(CLASS_NAME, "Successfully created config directory");
        else
            Log::e(CLASS_NAME, "Failed to create config directory");
    } else
        Log::d(CLASS_NAME, "Config directory already exists");
    QJsonObject obj;
    if (QFile::exists(m_configPath))
        if (JsonUtils::load(m_configPath, obj)) {
            m_generalOption.load(obj.value(m_generalOption.key()).toObject());
            m_audioOption.load(obj.value(m_audioOption.key()).toObject());
            m_appearanceOption.load(obj.value(m_appearanceOption.key()).toObject());
            m_g2pLanguageOption.load(obj.value(m_g2pLanguageOption.key()).toObject());
            m_fillLyricOption.load(obj.value(m_fillLyricOption.key()).toObject());
            m_inferenceOption.load(obj.value(m_inferenceOption.key()).toObject());
            m_automationOption.load(obj.value(m_automationOption.key()).toObject());
            m_developerOption.load(obj.value(m_developerOption.key()).toObject());
            m_windowOption.load(obj.value(m_windowOption.key()).toObject());
        }
    saveAndNotify(AppOptionsGlobal::All);
}

AppOptions::~AppOptions() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(AppOptions)

QString AppOptions::configPath() const {
    return m_configPath;
}

bool AppOptions::saveAndNotify(const AppOptionsGlobal::Option option) {
    const QJsonObject obj{
        {m_generalOption.key(),     m_generalOption.value()    },
        {m_audioOption.key(),       m_audioOption.value()      },
        {m_appearanceOption.key(),  m_appearanceOption.value() },
        {m_g2pLanguageOption.key(), m_g2pLanguageOption.value()},
        {m_fillLyricOption.key(),   m_fillLyricOption.value()  },
        {m_inferenceOption.key(),   m_inferenceOption.value()  },
        {m_automationOption.key(),  m_automationOption.value() },
        {m_developerOption.key(),   m_developerOption.value()  },
        {m_windowOption.key(),      m_windowOption.value()     }
    };

    const auto success = JsonUtils::save(m_configPath, obj);
    notifyOptionsChanged(option);
    return success;
}

GeneralOption *AppOptions::general() {
    return &m_generalOption;
}

void AppOptions::notifyOptionsChanged(const AppOptionsGlobal::Option option) {
    emit optionsChanged(option);
}

AudioOption *AppOptions::audio() {
    return &m_audioOption;
}

AppearanceOption *AppOptions::appearance() {
    return &m_appearanceOption;
}

G2pLanguageOption *AppOptions::g2pLanguage() {
    return &m_g2pLanguageOption;
}

FillLyricOption *AppOptions::fillLyric() {
    return &m_fillLyricOption;
}

InferenceOption *AppOptions::inference() {
    return &m_inferenceOption;
}

AutomationOption *AppOptions::automation() {
    return &m_automationOption;
}

AppOptionsGlobal::DeveloperSettings *AppOptions::developer() {
    return &m_developerOption.settings;
}

WindowOption *AppOptions::window() {
    return &m_windowOption;
}
