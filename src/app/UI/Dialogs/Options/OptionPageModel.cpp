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
#include <algorithm>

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

int OptionPageModel::choiceWidth(const QString &key) const {
    constexpr int emptyChoiceCharacters = 7;
    const QFontMetrics metrics(m_host->controlFont());
    const auto entries = choices().value(key).toList();
    int widest = entries.isEmpty() ? emptyChoiceCharacters * metrics.horizontalAdvance(u'x') : 0;
    for (const auto &entry : entries)
        widest =
            std::max(widest, metrics.boundingRect(entry.toMap().value("text").toString()).width());
    return widest + 48;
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

void OptionPageModel::browse(const QString &key) {
    WindowDialogs::chooseDirectory(
        m_host, QCoreApplication::translate("SettingsPathList", "Browse directory"), {},
        [page = QPointer(this), key](const QString &path) {
            if (!page)
                return;
            auto paths = page->values().value(key).toStringList();
            paths.append(QDir::toNativeSeparators(path));
            page->commit(key, paths);
        });
}

QStringList OptionPageModel::droppedPaths(const QString &, const QList<QUrl> &urls) const {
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
