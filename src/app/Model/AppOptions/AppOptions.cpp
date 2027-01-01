#define CLASS_NAME "AppOptions"

#include "AppOptions.h"

#include "Bootstrap/SingleInstanceIdentity.h"

#include <lite/Support/JsonUtils.h>
#include <lite/Support/Log.h>

#include <QDir>
#include <QFileInfo>

namespace {
    constexpr int schemaVersion = 1;
    using LoadStatus = AppOptions::LoadStatus;

    QString settingsPath() {
        return QDir(SingleInstanceIdentity::defaultDataDirectory())
            .absoluteFilePath(QStringLiteral("appConfig.json"));
    }

    LoadStatus readSettings(const QString &path, QJsonObject &object) {
        const QFileInfo file(path);
        if (!file.exists() && !file.isSymLink())
            return LoadStatus::Missing;
        if (!file.isFile())
            return LoadStatus::Unreadable;
        switch (JsonUtils::readObject(path, object)) {
            case JsonUtils::ReadResult::ReadError:
                return LoadStatus::Unreadable;
            case JsonUtils::ReadResult::InvalidJson:
                return LoadStatus::Invalid;
            case JsonUtils::ReadResult::Success:
                break;
        }
        const auto version = object.value(QStringLiteral("schemaVersion"));
        if (!version.isUndefined()) {
            if (version.toInteger() < 1)
                return LoadStatus::Invalid;
            if (version.toInteger() > schemaVersion)
                return LoadStatus::UnsupportedVersion;
        }
        return LoadStatus::Loaded;
    }

    // Retain extension fields and untouched values, including nested data that the
    // typed model does not represent. Omitted optional fields can still be cleared.
    QJsonObject mergeSettings(QJsonObject stored, const QJsonObject &before,
                              const QJsonObject &after) {
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            if (!after.contains(it.key()))
                stored.remove(it.key());
        }
        for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
            if (!stored.contains(it.key()) || it.value() != before.value(it.key()))
                stored.insert(it.key(), it.value());
        }
        return stored;
    }
}

AppOptionsGlobal::GraphicsBackend AppOptions::savedGraphicsBackend() {
    // Secondary instances may show a Quick handoff dialog but must never write preferences.
    AppearanceOption appearance;
    QJsonObject config;
    if (readSettings(settingsPath(), config) == LoadStatus::Loaded)
        appearance.load(config.value(appearance.key()).toObject());
    return appearance.graphicsBackend;
}

std::array<IOption *, 9> AppOptions::Values::groups() {
    return {&general,   &audio,      &appearance, &g2pLanguage, &fillLyric,
            &inference, &automation, &developer,  &window};
}

AppOptions::AppOptions(QObject *parent) : AppOptions(settingsPath(), parent) {
}

AppOptions::AppOptions(QString configPath, QObject *parent)
    : QObject(parent), m_configPath(std::move(configPath)) {
    QJsonObject object;
    m_loadStatus = readSettings(m_configPath, object);
    if (m_loadStatus == LoadStatus::Missing) {
        if (!QFileInfo(m_configPath).dir().mkpath(QStringLiteral(".")) || !persist())
            Log::e(CLASS_NAME, "Failed to create settings file: " + m_configPath);
        return;
    }
    if (m_loadStatus == LoadStatus::Loaded) {
        for (const auto *group : m_values.groups()) {
            const auto value = object.value(group->key());
            if (!value.isUndefined() && !value.isObject()) {
                m_loadStatus = LoadStatus::Invalid;
                break;
            }
        }
    }
    if (isReadOnly()) {
        Log::e(CLASS_NAME,
               "Cannot load settings. Repair or move the file and restart: " + m_configPath);
        return;
    }
    for (auto *group : m_values.groups()) {
        group->load(object.value(group->key()).toObject());
        m_serialized.insert(group->key(), group->value());
    }
    m_source = std::move(object);
    m_rollback = m_values;

    // Legacy profiles without a control port must keep the same endpoint on restart.
    const auto &key = m_values.automation.key();
    auto automation = m_source->value(key).toObject();
    if (!automation.contains(QStringLiteral("controlPort"))) {
        auto migrated = *m_source;
        automation.insert(QStringLiteral("controlPort"), int(m_values.automation.controlPort));
        migrated.insert(key, automation);
        if (!commitFile(std::move(migrated)))
            Log::e(CLASS_NAME, "Could not persist the generated automation port");
    }
}

AppOptions::~AppOptions() = default;

LITE_SINGLETON_IMPLEMENT_INSTANCE(AppOptions)

QString AppOptions::configPath() const {
    return m_configPath;
}

AppOptions::LoadStatus AppOptions::loadStatus() const {
    return m_loadStatus;
}

bool AppOptions::isReadOnly() const {
    return m_loadStatus != LoadStatus::Missing && m_loadStatus != LoadStatus::Loaded;
}

const AppOptions::RuntimeSettings &AppOptions::runtimeSettings() {
    if (!m_runtimeSettings) {
        // Hosts can supply startup overrides before constructing the first service.
        m_rollback = m_values;
        m_runtimeSettings = RuntimeSettings{
            .packageSearchPaths = m_values.general.packageSearchPaths,
            .executionProvider = m_values.inference.executionProvider,
            .selectedGpuIndex = m_values.inference.selectedGpuIndex,
            .selectedGpuId = m_values.inference.selectedGpuId,
            .runVocoderOnCpu = m_values.inference.runVocoderOnCpu,
        };
    }
    return *m_runtimeSettings;
}

void AppOptions::useFallbackExecutionProvider(const QString &provider) {
    runtimeSettings();
    m_runtimeSettings->executionProvider = provider;
    m_runtimeSettings->selectedGpuIndex = -1;
    m_runtimeSettings->selectedGpuId.clear();
}

bool AppOptions::canUpdateFile() const {
    if (isReadOnly())
        return false;
    QJsonObject object;
    const auto status = readSettings(m_configPath, object);
    return m_source ? status == LoadStatus::Loaded && object == *m_source
                    : status == LoadStatus::Missing;
}

bool AppOptions::commitFile(QJsonObject candidate) {
    if (!canUpdateFile()) {
        Log::e(CLASS_NAME, "Settings changed or became unreadable: " + m_configPath);
        return false;
    }
    if (!JsonUtils::save(m_configPath, candidate))
        return false;
    m_source = std::move(candidate);
    return true;
}

bool AppOptions::persist() {
    if (isReadOnly())
        return false;
    auto object = m_source.value_or(QJsonObject{});
    object.insert(QStringLiteral("schemaVersion"), schemaVersion);
    QJsonObject serialized;
    for (auto *group : m_values.groups()) {
        const auto &key = group->key();
        const auto value = group->value();
        auto stored = object.value(key).toObject();
        // Merge against the same theme keys that were loaded into the typed snapshot.
        if (group == &m_values.appearance)
            AppearanceOption::migrateLegacyTheme(stored);
        object.insert(key, mergeSettings(std::move(stored), m_serialized.value(key).toObject(),
                                         value));
        serialized.insert(key, value);
    }
    if (!commitFile(std::move(object)))
        return false;
    m_serialized = std::move(serialized);
    m_rollback = m_values;
    return true;
}

bool AppOptions::saveAndNotify(const AppOptionsGlobal::Option option,
                               const std::function<void()> &onCommitted) {
    if (!persist()) {
        m_values = m_rollback;
        return false;
    }
    if (onCommitted)
        onCommitted();
    notifyOptionsChanged(option);
    return true;
}

bool AppOptions::updateAndNotify(const AppOptionsGlobal::Option option,
                                 const std::function<void()> &edit,
                                 const std::function<void()> &onCommitted) {
    // Keep any session overrides made since the last successful disk write.
    m_rollback = m_values;
    edit();
    return saveAndNotify(option, onCommitted);
}

GeneralOption *AppOptions::general() {
    return &m_values.general;
}

void AppOptions::notifyOptionsChanged(const AppOptionsGlobal::Option option) {
    emit optionsChanged(option);
}

AudioOption *AppOptions::audio() {
    return &m_values.audio;
}

AppearanceOption *AppOptions::appearance() {
    return &m_values.appearance;
}

G2pLanguageOption *AppOptions::g2pLanguage() {
    return &m_values.g2pLanguage;
}

FillLyricOption *AppOptions::fillLyric() {
    return &m_values.fillLyric;
}

InferenceOption *AppOptions::inference() {
    return &m_values.inference;
}

AutomationOption *AppOptions::automation() {
    return &m_values.automation;
}

AppOptionsGlobal::DeveloperSettings *AppOptions::developer() {
    return &m_values.developer.settings;
}

WindowOption *AppOptions::window() {
    return &m_values.window;
}
