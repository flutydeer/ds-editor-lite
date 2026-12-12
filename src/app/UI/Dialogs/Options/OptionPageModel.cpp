#include "OptionPageModel.h"

#include "AppOptionsDialog.h"
#include "Model/AppOptions/AppOptions.h"
#include "Utils/Decibellinearizer.h"
#include "UI/Utils/NumericExpression.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QPointer>
#include <qqml.h>
#include <algorithm>

static void registerSettingsKeys() {
    qmlRegisterUncreatableMetaObject(Setting::staticMetaObject, "DsEditor.Options", 1, 0,
                                     "Setting", "Settings page identifiers");
}
Q_COREAPP_STARTUP_FUNCTION(registerSettingsKeys)

OptionPageModel::OptionPageModel(AppOptionsDialog *host, AppOptionsGlobal::Option option)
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

int OptionPageModel::choiceWidth(Setting::Key key, const QVariantList &entries,
                                 const QFont &font) const {
    constexpr int emptyChoiceCharacters = 7;
    const QFontMetrics metrics(font);
    const bool language = key == Key::SingingLanguage;
    int widest = 0;
    for (const auto &entry : entries) {
        const auto text = entry.toMap().value(QStringLiteral("text")).toString();
        const int width = language ? metrics.horizontalAdvance(text)
                                   : metrics.boundingRect(text).width();
        widest = std::max(widest, width);
    }
    if (entries.isEmpty() && !language)
        widest = emptyChoiceCharacters * metrics.horizontalAdvance(u'x');
    return widest + (language ? 52 : 48);
}

double OptionPageModel::decibelsToSlider(double value) const {
    return DecibelLinearizer::decibelToLinearValue(value);
}

double OptionPageModel::sliderToDecibels(double value) const {
    return DecibelLinearizer::linearValueToDecibel(value);
}

double OptionPageModel::evaluateExpression(QString text) const {
    return NumericExpression::evaluate(std::move(text));
}

void OptionPageModel::browse(Setting::Key key) {
    WindowDialogs::chooseDirectory(
        m_host, QCoreApplication::translate("SettingsPathList", "Browse directory"), {},
        [page = QPointer(this), key](const QString &path) {
            if (!page)
                return;
            auto paths = page->values().get(key).toStringList();
            paths.append(QDir::toNativeSeparators(path));
            page->commit(key, paths);
        });
}

QStringList OptionPageModel::droppedPaths(Setting::Key, const QList<QUrl> &urls) const {
    QStringList entries;
    for (const auto &url : urls) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir())
            entries.append(QDir::toNativeSeparators(url.toLocalFile()));
    }
    return entries;
}

bool OptionPageModel::fail(const QString &message) {
    emit valuesChanged();
    emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "Options"), message, false);
    return false;
}
