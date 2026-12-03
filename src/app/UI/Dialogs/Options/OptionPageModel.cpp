#include "OptionPageModel.h"

#include "Model/AppOptions/AppOptions.h"
#include <QCoreApplication>
#include <QFontMetrics>
#include <QWidget>
#include <algorithm>

OptionPageModel::OptionPageModel(QWidget *host, AppOptionsGlobal::Option option)
    : QObject(host), m_host(host) {
    connect(appOptions, &AppOptions::optionsChanged, this,
            [this, option](AppOptionsGlobal::Option changed) {
                if (changed == option || changed == AppOptionsGlobal::All)
                    emit valuesChanged();
            });
}

QVariantMap OptionPageModel::choice(const QString &text, const QVariant &value) {
    return {
        {"text",  text },
        {"value", value}
    };
}

int OptionPageModel::choiceWidth(const QString &key) const {
    const QFontMetrics metrics(m_host->font());
    int widest = 0;
    for (const auto &entry : choices().value(key).toList())
        widest =
            std::max(widest, metrics.boundingRect(entry.toMap().value("text").toString()).width());
    return widest + 48;
}

bool OptionPageModel::fail(const QString &message) {
    emit valuesChanged();
    emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"), message, false);
    return false;
}
