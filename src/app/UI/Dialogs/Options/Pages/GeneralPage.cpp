#include "GeneralPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/AppGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Utils/LanguageDisplayUtils.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QJSValue>
#include <QTimer>
#include <QWidget>
#include <algorithm>

using AppOptionsGlobal::ProjectWindowMode;

GeneralPage::GeneralPage(QWidget *host) : OptionPageModel(host, AppOptionsGlobal::General) {
}

QVariantMap GeneralPage::values() const {
    const auto *settings = appOptions->general();
    return {
        {"uiLanguage",      settings->uiLanguage                                               },
        {"projectWindow",   int(settings->projectWindowMode)                                   },
        {"singingLanguage", settings->defaultSingingLanguage                                   },
        {"lyric",           settings->defaultLyricForLanguage(settings->defaultSingingLanguage)},
        {"fingerDraw",      settings->drawParamWithFinger                                      },
        {"packagePaths",    settings->packageSearchPaths                                       },
        {"gameDirectory",   settings->gameDir                                                  },
        {"pitchModelPath",  settings->rmvpePath                                                },
        {"libreSvipPath",   settings->libreSVIPPath                                            }
    };
}

QVariantMap GeneralPage::choices() const {
    const QVariantList uiLanguages{
        choice(tr("Auto Detect"), UiLanguageManager::System),
        choice(QStringLiteral("English"), UiLanguageManager::English),
        choice(QStringLiteral("简体中文"), UiLanguageManager::SimplifiedChinese)};
    const QVariantList projectModes{
        choice(tr("Always Ask"), int(ProjectWindowMode::Ask)),
        choice(tr("Current Window"), int(ProjectWindowMode::CurrentWindow)),
        choice(tr("New Window"), int(ProjectWindowMode::NewWindow))};
    QVariantList languages;
    const auto current = appOptions->general()->defaultSingingLanguage;
    for (const auto &id : AppGlobal::languageNames)
        languages.append(choice(LanguageDisplayUtils::displayName(id), id));
    if (!current.isEmpty() && !AppGlobal::languageNames.contains(current))
        languages.append(choice(current, current));
    return {
        {"uiLanguage",      uiLanguages },
        {"projectWindow",   projectModes},
        {"singingLanguage", languages   }
    };
}

int GeneralPage::choiceWidth(const QString &key) const {
    if (key != QStringLiteral("singingLanguage"))
        return OptionPageModel::choiceWidth(key);
    const QFontMetrics metrics(m_host->font());
    int width = 0;
    for (const auto &entry : choices().value(key).toList())
        width = std::max(width, metrics.horizontalAdvance(entry.toMap().value("text").toString()));
    return width + 52;
}

bool GeneralPage::commit(const QString &key, const QVariant &value) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    if (key == QStringLiteral("packagePaths")) {
        const auto paths = value.metaType() == QMetaType::fromType<QJSValue>()
                               ? value.value<QJSValue>().toVariant().toStringList()
                               : value.toStringList();
        const auto result = runtime->settings().setPackageSearchPaths({}, paths);
        return result || fail(result.getError().message);
    }
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return fail(snapshot.getError().message);
    auto general = snapshot.get().general;
    if (key == QStringLiteral("uiLanguage"))
        general.uiLanguage = value.toString();
    else if (key == QStringLiteral("projectWindow"))
        general.projectWindowMode = static_cast<ProjectWindowMode>(value.toInt());
    else if (key == QStringLiteral("singingLanguage"))
        general.defaultSingingLanguage = value.toString();
    else if (key == QStringLiteral("lyric"))
        general.defaultLyrics[general.defaultSingingLanguage] = value.toString();
    else if (key == QStringLiteral("fingerDraw"))
        general.drawParamWithFinger = value.toBool();
    else if (key == QStringLiteral("gameDirectory"))
        general.gameDirectory = value.toString();
    else if (key == QStringLiteral("pitchModelPath"))
        general.pitchModelPath = value.toString();
    else if (key == QStringLiteral("libreSvipPath"))
        general.libreSvipPath = value.toString();
    else
        return false;
    const auto result = runtime->settings().updateGeneral({}, general);
    if (!result)
        return fail(result.getError().message);
    if (key == QStringLiteral("uiLanguage") &&
        general.uiLanguage != snapshot.get().general.uiLanguage) {
        if (auto *manager = UiLanguageManager::instance())
            QTimer::singleShot(0, manager, [manager] {
                manager->setPreference(appOptions->general()->uiLanguage);
            });
    }
    emit valuesChanged();
    return true;
}

void GeneralPage::browse(const QString &key) {
    if (key == QStringLiteral("packagePaths")) {
        const auto path = WindowDialogs::getExistingDirectory(
            m_host, QCoreApplication::translate("PathEditor", "Browse directory"));
        if (!path.isEmpty()) {
            auto paths = appOptions->general()->packageSearchPaths;
            paths.append(QDir::toNativeSeparators(path));
            commit(key, paths);
        }
        return;
    }
    QString path;
    if (key == QStringLiteral("gameDirectory")) {
        path = WindowDialogs::getExistingDirectory(
            m_host, QCoreApplication::translate("FileSelector", "Select a Folder"),
            QDir::currentPath());
    } else if (key == QStringLiteral("pitchModelPath") || key == QStringLiteral("libreSvipPath")) {
        const auto filter = key == QStringLiteral("pitchModelPath")
                                ? tr("ONNX Files (*.onnx);;All Files (*)")
                                : tr("Executable (*.exe)");
        path = WindowDialogs::getOpenFileName(
            m_host, QCoreApplication::translate("FileSelector", "Select a File"),
            QDir::currentPath(), filter);
    }
    if (!path.isEmpty())
        commit(key, path);
}

QStringList GeneralPage::droppedPaths(const QString &key, const QList<QUrl> &urls) const {
    QStringList paths;
    for (const auto &url : urls) {
        if (!url.isLocalFile())
            continue;
        const auto path = url.toLocalFile();
        const QFileInfo info(path);
        if (key == QStringLiteral("packagePaths")) {
            if (info.isDir())
                paths.append(QDir::toNativeSeparators(path));
        } else if ((key == QStringLiteral("gameDirectory") && info.isDir()) ||
                   (key == QStringLiteral("pitchModelPath") && info.isFile() &&
                    info.suffix().compare(QStringLiteral("onnx"), Qt::CaseInsensitive) == 0) ||
                   key == QStringLiteral("libreSvipPath")) {
            return {path};
        }
    }
    return paths;
}
