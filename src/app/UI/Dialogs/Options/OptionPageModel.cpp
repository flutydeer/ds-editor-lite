#include "OptionPageModel.h"

#include "Model/AppOptions/AppOptions.h"
#include "Utils/Decibellinearizer.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QWidget>
#include <algorithm>
#include <limits>
#include <QtMath>
#include <tinyexpr.h>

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

double OptionPageModel::decibelsToSlider(double value) const {
    return DecibelLinearizer::decibelToLinearValue(value);
}

double OptionPageModel::sliderToDecibels(double value) const {
    return DecibelLinearizer::linearValueToDecibel(value);
}

double OptionPageModel::evaluateExpression(QString text) const {
    bool ok = false;
    const auto localized = QLocale().toDouble(text, &ok);
    if (ok)
        return localized;
    for (auto &ch : text) {
        if (ch.unicode() >= 0xff01 && ch.unicode() <= 0xff5e)
            ch = QChar(ch.unicode() - 0xfee0);
    }
    text.replace(QLocale().decimalPoint(), QStringLiteral("."));
    int error = 0;
    const auto result = te_interp(text.toUtf8(), &error);
    return error || !qIsFinite(result) ? std::numeric_limits<double>::quiet_NaN() : result;
}

void OptionPageModel::browse(const QString &key) {
    const auto path = WindowDialogs::getExistingDirectory(
        m_host, QCoreApplication::translate("PathEditor", "Browse directory"));
    if (!path.isEmpty()) {
        auto paths = values().value(key).toStringList();
        paths.append(QDir::toNativeSeparators(path));
        commit(key, paths);
    }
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
