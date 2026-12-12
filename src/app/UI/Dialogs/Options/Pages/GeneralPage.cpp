#include "GeneralPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Global/AppGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Window/DocumentWindowManager.h"
#include "Utils/LanguageDisplayUtils.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QJSValue>
#include <QPointer>
#include <QTimer>
#include <algorithm>

using AppOptionsGlobal::ProjectWindowMode;

GeneralPage::GeneralPage(AppOptionsDialog *host) : OptionPageModel(host, AppOptionsGlobal::General) {
}

QVariantMap GeneralPage::values() const {
    const auto *settings = appOptions->general();
    return {
        {"uiLanguage",      settings->uiLanguage                                               },
        {"projectWindow",   int(settings->projectWindowMode)                                   },
        {"singingLanguage", settings->defaultSingingLanguage                                   },
        {"lyric",           settings->defaultLyricForLanguage(settings->defaultSingingLanguage)},
        {"fingerDraw",      settings->drawParamWithFinger                                      },
        {"autoRecovery",    settings->autoRecoveryEnabled                                     },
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
    const QFontMetrics metrics(m_host->controlFont());
    int width = 0;
    for (const auto &entry : choices().value(key).toList())
        width = std::max(width, metrics.horizontalAdvance(entry.toMap().value("text").toString()));
    return width + 52;
}

bool GeneralPage::confirmDisablingAutoRecovery() const {
    // Include backups the recovery scan could not parse, as removeAll also deletes them.
    const int pending = AutoRecover::storedBackupCount();
    if (!pending)
        return true;
    MessageDialog dialog(tr("Disable automatic recovery"),
                         tr("Disabling automatic recovery deletes the %1 existing backup(s). Their "
                            "unsaved content cannot be recovered.").arg(pending),
                         m_host);
    dialog.setProjectModal();
    dialog.addButton(tr("Cancel"), -1, QDialogButtonBox::RejectRole);
    dialog.addButton(tr("Disable and Delete"), 1, QDialogButtonBox::DestructiveRole);
    return dialog.exec() == 1;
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
    else if (key == QStringLiteral("autoRecovery"))
        general.autoRecoveryEnabled = value.toBool();
    else if (key == QStringLiteral("gameDirectory"))
        general.gameDirectory = value.toString();
    else if (key == QStringLiteral("pitchModelPath"))
        general.pitchModelPath = value.toString();
    else if (key == QStringLiteral("libreSvipPath"))
        general.libreSvipPath = value.toString();
    else
        return false;
    const bool disabling = snapshot.get().general.autoRecoveryEnabled && !general.autoRecoveryEnabled;
    if (disabling && !confirmDisablingAutoRecovery())
        return false;
    const auto result = runtime->settings().updateGeneral({}, general);
    if (!result)
        return fail(result.getError().message);
    if (disabling) {
        // Only remove backups after the setting has been saved, including any pending writes.
        if (auto *manager = DocumentWindowManager::instance()) {
            manager->dismissRecoveryDialog();
            manager->discardRecoveryBackups();
        }
        AutoRecover::removeAll();
    }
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
        OptionPageModel::browse(key);
        return;
    }
    if (key == QStringLiteral("gameDirectory")) {
        WindowDialogs::chooseDirectory(
            m_host, QCoreApplication::translate("SettingsFileField", "Select a Folder"),
            QDir::currentPath(), [page = QPointer(this), key](const QString &path) {
                if (page)
                    page->commit(key, path);
            });
    } else if (key == QStringLiteral("pitchModelPath") || key == QStringLiteral("libreSvipPath")) {
        const auto filter = key == QStringLiteral("pitchModelPath")
                                ? tr("ONNX Files (*.onnx);;All Files (*)")
                                : tr("Executable (*.exe)");
        WindowDialogs::chooseFiles(m_host, WindowDialogs::FileMode::OpenFile,
            QCoreApplication::translate("SettingsFileField", "Select a File"),
            QDir::currentPath(), filter, [page = QPointer(this), key](const auto &selection) {
                if (page && !selection.paths.isEmpty())
                    page->commit(key, selection.paths.first());
            });
    }
}

QStringList GeneralPage::droppedPaths(const QString &key, const QList<QUrl> &urls) const {
    if (key == QStringLiteral("packagePaths"))
        return OptionPageModel::droppedPaths(key, urls);
    for (const auto &url : urls) {
        if (!url.isLocalFile())
            continue;
        const auto path = url.toLocalFile();
        const QFileInfo info(path);
        if ((key == QStringLiteral("gameDirectory") && info.isDir()) ||
            (key == QStringLiteral("pitchModelPath") && info.isFile() &&
             info.suffix().compare(QStringLiteral("onnx"), Qt::CaseInsensitive) == 0) ||
            key == QStringLiteral("libreSvipPath")) {
            return {path};
        }
    }
    return {};
}
