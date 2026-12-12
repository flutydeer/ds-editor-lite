#include "DeveloperOption.h"

void DeveloperOption::load(const QJsonObject &object) {
    settings = {};
    for (const auto &[key, field] : AppOptionsGlobal::developerSwitches) {
        const auto value = object.value(QLatin1String(key));
        if (value.isBool())
            settings.*field = value.toBool();
    }
    const auto days = object.value(QLatin1String(AppOptionsGlobal::retentionKey))
                          .toInt(AppOptionsGlobal::defaultRecoveryRetentionDays);
    if (days >= 0)
        settings.autoRecoveryRetentionDays = days;
}

void DeveloperOption::save(QJsonObject &object) {
    object = {{QLatin1String(AppOptionsGlobal::retentionKey), settings.autoRecoveryRetentionDays}};
    for (const auto &[key, field] : AppOptionsGlobal::developerSwitches)
        object.insert(QLatin1String(key), settings.*field);
}
