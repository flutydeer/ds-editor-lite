#pragma once

#include <lite/Support/StringUtils.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace FillLyric::RuleFiles {
    inline std::filesystem::path directory(const QString &name) {
        const QDir appDir(QCoreApplication::applicationDirPath());
        return StringUtils::qstr_to_path(appDir.filePath(QStringLiteral("configs/") + name));
    }

    template <typename Parse>
    bool load(const std::filesystem::path &directory, QString *error, Parse parse) {
        if (error)
            error->clear();
        const auto fail = [error](const QString &path) {
            const auto message =
                QCoreApplication::translate(
                    "LyricRules",
                    "Cannot load lyric rules from %1. Restore the files and try again.")
                    .arg(QDir::toNativeSeparators(path));
            if (error)
                *error = message;
            qWarning().noquote() << message;
            return false;
        };
        const QDir dir(StringUtils::path_to_qstr(directory));
        if (directory.empty() || !dir.exists() || !dir.isReadable())
            return fail(dir.absolutePath());
        const auto files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        if (files.isEmpty())
            return fail(dir.absolutePath());
        for (const auto &entry : files) {
            QFile file(entry.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly))
                return fail(file.fileName());
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (file.error() != QFileDevice::NoError || !document.isObject() ||
                !parse(entry.completeBaseName(), document.object()))
                return fail(file.fileName());
        }
        return true;
    }
}
