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
#include <QJSValue>
#include <QPointer>
#include <QTimer>

using AppOptionsGlobal::ProjectWindowMode;

GeneralPage::GeneralPage(AppOptionsDialog *host) : OptionPageModel(host, AppOptionsGlobal::General) {
}

OptionValues GeneralPage::values() const {
    const auto *settings = appOptions->general();
    return {
        {Key::UiLanguage, settings->uiLanguage},
        {Key::ProjectWindow, int(settings->projectWindowMode)},
        {Key::SingingLanguage, settings->defaultSingingLanguage},
        {Key::Lyric, settings->defaultLyricForLanguage(settings->defaultSingingLanguage)},
        {Key::FingerDraw, settings->drawParamWithFinger},
        {Key::AutoRecovery, settings->autoRecoveryEnabled},
        {Key::PackagePaths, settings->packageSearchPaths},
        {Key::GameDirectory, settings->gameDir},
        {Key::PitchModelPath, settings->rmvpePath},
        {Key::LibreSvipPath, settings->libreSVIPPath}
    };
}

OptionValues GeneralPage::choices() const {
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
        {Key::UiLanguage, uiLanguages},
        {Key::ProjectWindow, projectModes},
        {Key::SingingLanguage, languages}
    };
}

bool GeneralPage::commit(Setting::Key key, const QVariant &value) {
    if (key == Key::AutoRecovery && !value.toBool() &&
        appOptions->general()->autoRecoveryEnabled) {
        const int pending = AutoRecover::storedBackupCount();
        if (pending > 0) {
            MessageDialog::confirmDestructive(
                *m_host, tr("Disable automatic recovery"),
                tr("Disabling automatic recovery deletes the %1 existing backup(s). Their "
                   "unsaved content cannot be recovered.").arg(pending),
                tr("Disable and Delete"), [page = QPointer(this), key] {
                    if (page)
                        page->apply(key, false);
                });
            return false;
        }
    }
    return apply(key, value);
}

bool GeneralPage::apply(Setting::Key key, const QVariant &value) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    if (key == Key::PackagePaths) {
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
    if (key == Key::UiLanguage)
        general.uiLanguage = value.toString();
    else if (key == Key::ProjectWindow)
        general.projectWindowMode = static_cast<ProjectWindowMode>(value.toInt());
    else if (key == Key::SingingLanguage)
        general.defaultSingingLanguage = value.toString();
    else if (key == Key::Lyric)
        general.defaultLyrics[general.defaultSingingLanguage] = value.toString();
    else if (key == Key::FingerDraw)
        general.drawParamWithFinger = value.toBool();
    else if (key == Key::AutoRecovery)
        general.autoRecoveryEnabled = value.toBool();
    else if (key == Key::GameDirectory)
        general.gameDirectory = value.toString();
    else if (key == Key::PitchModelPath)
        general.pitchModelPath = value.toString();
    else if (key == Key::LibreSvipPath)
        general.libreSvipPath = value.toString();
    else
        return false;
    const bool disabling = snapshot.get().general.autoRecoveryEnabled && !general.autoRecoveryEnabled;
    const auto result = runtime->settings().updateGeneral({}, general);
    if (!result)
        return fail(result.getError().message);
    if (disabling) {
        const auto remaining = DocumentWindowManager::clearRecoveryBackups();
        if (!remaining.isEmpty())
            emit writeFailed(tr("Could not delete backups"), remaining.join(u'\n'), true);
    }
    if (key == Key::UiLanguage &&
        general.uiLanguage != snapshot.get().general.uiLanguage) {
        if (auto *manager = UiLanguageManager::instance())
            QTimer::singleShot(0, manager, [manager] {
                manager->setPreference(appOptions->general()->uiLanguage);
            });
    }
    emit valuesChanged();
    return true;
}

void GeneralPage::browse(Setting::Key key) {
    if (key == Key::PackagePaths) {
        OptionPageModel::browse(key);
        return;
    }
    if (key == Key::GameDirectory) {
        WindowDialogs::chooseDirectory(
            m_host, QCoreApplication::translate("SettingsFileField", "Select a Folder"),
            QDir::currentPath(), [page = QPointer(this), key](const QString &path) {
                if (page)
                    page->commit(key, path);
            });
    } else if (key == Key::PitchModelPath || key == Key::LibreSvipPath) {
        const auto filter = key == Key::PitchModelPath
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

QStringList GeneralPage::droppedPaths(Setting::Key key, const QList<QUrl> &urls) const {
    if (key == Key::PackagePaths)
        return OptionPageModel::droppedPaths(key, urls);
    for (const auto &url : urls) {
        if (!url.isLocalFile())
            continue;
        const auto path = url.toLocalFile();
        const QFileInfo info(path);
        if ((key == Key::GameDirectory && info.isDir()) ||
            (key == Key::PitchModelPath && info.isFile() &&
             info.suffix().compare(QStringLiteral("onnx"), Qt::CaseInsensitive) == 0) ||
            key == Key::LibreSvipPath) {
            return {path};
        }
    }
    return {};
}
