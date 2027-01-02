#include <QJsonArray>

#include "GeneralOption.h"

namespace {
    constexpr int maxRecentProjectFiles = 10;
    using AppOptionsGlobal::ProjectWindowMode;
    const QMap<QString, ProjectWindowMode> projectWindowModes{
        {QStringLiteral("ask"), ProjectWindowMode::Ask},
        {QStringLiteral("currentWindow"), ProjectWindowMode::CurrentWindow},
        {QStringLiteral("newWindow"), ProjectWindowMode::NewWindow},
    };
    const QMap<QString, DspxParamSemantics> dspxParamSemanticsNames{
        {QStringLiteral("compatible"), DspxParamSemantics::Compatible},
        {QStringLiteral("standard"), DspxParamSemantics::Standard},
    };

    bool recentProjectPathsEqual(const QString &lhs, const QString &rhs) {
#ifdef Q_OS_WIN
        return QString::compare(lhs, rhs, Qt::CaseInsensitive) == 0;
#else
        return lhs == rhs;
#endif
    }
}

void GeneralOption::load(const QJsonObject &object) {
    projectWindowMode = projectWindowModes.value(
        object.value(QStringLiteral("projectWindowMode")).toString(), ProjectWindowMode::Ask);
    dspxParamSemantics = dspxParamSemanticsNames.value(
        object.value(QStringLiteral("dspxParamSemantics")).toString(),
        DspxParamSemantics::Standard);
    if (object.contains(uiLanguageKey)) {
        const auto value = object.value(uiLanguageKey).toString();
        if (value == "en_US" || value == "zh_CN")
            uiLanguage = value;
        else
            uiLanguage = "system";
    }
    if (object.contains(defaultSingingLanguageKey))
        defaultSingingLanguage = object[defaultSingingLanguageKey].toString();

    if (object.contains(defaultLyricsKey)) {
        const auto obj = object[defaultLyricsKey].toObject();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it)
            defaultLyrics[it.key()] = it.value().toString();
    }

    if (const auto it = object.constFind(packageSearchPathsKey); it != object.constEnd()) {
        QStringList paths;
        if (it->isArray()) {
            const auto arr = it->toArray();
            for (auto item : std::as_const(arr)) {
                if (item.isString()) {
                    paths.append(item.toString());
                }
            }
        } else if (it->isString()) {
            paths.append(it->toString());
        }
        packageSearchPaths = std::move(paths);
    } else {
        packageSearchPaths = {};
    }

    recentProjectFiles.clear();
    if (const auto it = object.constFind(recentProjectFilesKey);
        it != object.constEnd() && it->isArray()) {
        const auto arr = it->toArray();
        for (auto item : arr) {
            if (!item.isString())
                continue;
            const auto path = item.toString();
            if (path.isEmpty())
                continue;
            bool duplicated = false;
            for (const auto &file : std::as_const(recentProjectFiles)) {
                if (recentProjectPathsEqual(file, path)) {
                    duplicated = true;
                    break;
                }
            }
            if (duplicated)
                continue;
            recentProjectFiles.append(path);
            if (recentProjectFiles.size() >= maxRecentProjectFiles)
                break;
        }
    }

    if (object.contains(speakerMixPresetsKey))
        speakerMixPresets = object[speakerMixPresetsKey];

    load_previewNotesWhileEditing(object);
    load_drawParamWithFinger(object);
    load_autoRecoveryEnabled(object);
    load_dspxParamAutoDetect(object);

    if (object.contains(gameDirKey))
        gameDir = object[gameDirKey].toString();
    if (object.contains(rmvpePathKey))
        rmvpePath = object[rmvpePathKey].toString();
    if (object.contains(libreSVIPPathKey))
        libreSVIPPath = object[libreSVIPPathKey].toString();
}

void GeneralOption::save(QJsonObject &object) {
    QJsonObject lyricsObj;
    for (auto it = defaultLyrics.constBegin(); it != defaultLyrics.constEnd(); ++it)
        lyricsObj[it.key()] = it.value();

    object = {
        {QStringLiteral("projectWindowMode"), projectWindowModes.key(projectWindowMode)},
        {uiLanguageKey,             uiLanguage                                    },
        {defaultSingingLanguageKey, defaultSingingLanguage                        },
        {defaultLyricsKey,          lyricsObj                                     },
        {packageSearchPathsKey,     QJsonArray::fromStringList(packageSearchPaths)},
        {recentProjectFilesKey,     QJsonArray::fromStringList(recentProjectFiles)},
        {speakerMixPresetsKey,      speakerMixPresets                             },
        serialize_previewNotesWhileEditing(),
        serialize_drawParamWithFinger(),
        serialize_autoRecoveryEnabled(),
        serialize_gameDir(),
        serialize_rmvpePath(),
        serialize_libreSVIPPath(),
        {QStringLiteral("dspxParamSemantics"),
         dspxParamSemanticsNames.key(dspxParamSemantics, QStringLiteral("standard"))},
        serialize_dspxParamAutoDetect()
    };
}

void GeneralOption::setPackageSearchPathsAndNotify(QStringList paths) {
    packageSearchPaths = std::move(paths);
    // Q_EMIT packageSearchPathsChanged();
}

QString GeneralOption::defaultLyricForLanguage(const QString &language) const {
    if (auto it = defaultLyrics.find(language); it != defaultLyrics.end())
        return it.value();
    return "la";
}
