#include "DeveloperOption.h"

namespace {
    constexpr auto retentionKey = "autoRecoveryRetentionDays";
}

void DeveloperOption::load(const QJsonObject &object) {
    settings = {};
    for (const auto &option : switches) {
        const auto value = object.value(QLatin1String(option.jsonKey));
        if (value.isBool())
            settings.*(option.field) = value.toBool();
    }
    const auto days = object.value(QLatin1String(retentionKey))
                          .toInt(AppOptionsGlobal::defaultRecoveryRetentionDays);
    if (days >= 0)
        settings.autoRecoveryRetentionDays = days;
}

void DeveloperOption::save(QJsonObject &object) {
    object = {{QLatin1String(retentionKey), settings.autoRecoveryRetentionDays}};
    for (const auto &option : switches)
        object.insert(QLatin1String(option.jsonKey), settings.*(option.field));
}
