#ifndef GENERALOPTION_H
#define GENERALOPTION_H

// #include <QVersionNumber>

#include <QJsonValue>
#include <QMap>

#include "Global/AppGlobal.h"
#include "Global/AppOptionsGlobal.h"
#include <lite/ProjectModel/AppModel/Params.h>
#include "Model/AppOptions/IOption.h"
#include <lite/ADT/Property.h>

class GeneralOption final : public IOption {
public:
    explicit GeneralOption() : IOption("general") {};

    void load(const QJsonObject &object) override;
    void save(QJsonObject &object) override;
    void setPackageSearchPathsAndNotify(QStringList paths);
    QString defaultLyricForLanguage(const QString &language) const;

    QString defaultSingingLanguage = "cmn";
    QString uiLanguage = "system";
    AppOptionsGlobal::ProjectWindowMode projectWindowMode = AppOptionsGlobal::ProjectWindowMode::Ask;
    QMap<QString, QString> defaultLyrics{
        {"cmn", "啦"},
        {"eng", "la"},
        {"jpn", "ら"},
        {"yue", "啦"}
    };
    QStringList packageSearchPaths;
    QStringList recentProjectFiles;
    QJsonValue speakerMixPresets;
    LITE_OPTION_ITEM(bool, previewNotesWhileEditing, true)
    // Whether a finger may draw parameter curves in the clip editor. Off by
    // default: a finger on the parameter panel (or with a pitch tool armed in
    // the piano roll) scrolls the timeline instead, and the tool belongs to the
    // pen and the mouse. The speaker mix editor is not covered.
    LITE_OPTION_ITEM(bool, drawParamWithFinger, false)
    // Periodic recovery backups for unsaved edits. On by default: protecting unsaved work is the
    // expected behaviour, and the backups only exist while a document is off its save point.
    LITE_OPTION_ITEM(bool, autoRecoveryEnabled, true)
    LITE_OPTION_ITEM(QString, gameDir, QString())
    LITE_OPTION_ITEM(QString, rmvpePath, QString())
    LITE_OPTION_ITEM(QString, libreSVIPPath, QString())


public:
    Property<ParamInfo::Name> defaultForegroundParam = ParamInfo::Breathiness;
    Property<ParamInfo::Name> defaultBackgroundParam = ParamInfo::Tension;

private:
    inline static const QString defaultSingingLanguageKey = "defaultSingLanguage";
    inline static const QString uiLanguageKey = "uiLanguage";
    inline static const QString defaultLyricsKey = "defaultLyrics";
    inline static const QString packageSearchPathsKey = "packageSearchPaths";
    inline static const QString recentProjectFilesKey = "recentProjectFiles";
    inline static const QString speakerMixPresetsKey = "speakerMixPresets";
};


#endif // GENERALOPTION_H
