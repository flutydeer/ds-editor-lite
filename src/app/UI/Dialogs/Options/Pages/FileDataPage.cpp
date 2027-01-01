#include "FileDataPage.h"

#include "Model/AppOptions/AppOptions.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Window/DocumentWindowManager.h"
#include "Utils/AppAutoRecoverDirectory.h"
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <qtconcurrentrun.h>
#include <QMCore/qmsystem.h>
#include <algorithm>

FileDataPage::FileDataPage(AppOptionsDialog *host)
    : OptionPageModel(host, {AppOptionsGlobal::General, AppOptionsGlobal::Inference,
                             AppOptionsGlobal::DeveloperOptions}),
      m_scanWatcher(this) {
    connect(&m_scanWatcher, &QFutureWatcherBase::finished, this, [this] {
        m_cache = m_scanWatcher.result();
        m_scanState = ScanState::Ready;
        emit valuesChanged();
    });
    startCacheScan();
}

OptionValues FileDataPage::values() const {
    const auto *general = appOptions->general();
    return {
        {Key::GameDirectory,             general->gameDir                                           },
        {Key::PitchModelPath,            general->rmvpePath                                         },
        {Key::LibreSvipPath,             general->libreSVIPPath                                     },
        {Key::PackagePaths,              general->packageSearchPaths                                },
        {Key::AutoRecovery,              general->autoRecoveryEnabled                               },
        {Key::AutoRecoveryRetentionDays, appOptions->developer()->autoRecoveryRetentionDays         },
        {Key::CacheText,                 cacheDescription()                                         },
        {Key::CanScan,                   m_scanState == ScanState::Ready                            },
        {Key::CanClean,                  m_scanState == ScanState::Ready && !m_cache.files.isEmpty()}
    };
}

OptionChoices FileDataPage::choices() const {
    QList<int> periods{7, AppOptionsGlobal::defaultRecoveryRetentionDays, 90};
    const int current = appOptions->developer()->autoRecoveryRetentionDays;
    if (current > 0 && !periods.contains(current))
        periods.append(current);
    OptionChoiceList entries;
    for (const int days : periods)
        entries.append(choice(days == 1 ? tr("1 day") : tr("%1 days").arg(days), days));
    entries.append(choice(tr("Keep until the size limit"), 0));
    return {
        {Key::AutoRecoveryRetentionDays, entries}
    };
}

bool FileDataPage::commit(Setting::Key key, const QVariant &value) {
    if (key == Key::AutoRecoveryRetentionDays) {
        const auto edit = readSettings();
        if (!edit)
            return false;
        auto settings = edit->original.developer;
        bool valid = false;
        const int days = value.toInt(&valid);
        if (!valid)
            return false;
        settings.autoRecoveryRetentionDays = days;
        const auto result = edit->facade.updateDeveloper({}, settings);
        if (!result)
            return fail(result.getError().message);
        emit valuesChanged();
        return true;
    }
    return applyGeneral(key, value);
}

bool FileDataPage::applyGeneral(Setting::Key key, const QVariant &value,
                                const QSet<QString> &confirmedIds) {
    if (key == Key::PackagePaths) {
        auto *facade = settingsFacade();
        if (!facade)
            return false;
        const auto paths = value.toStringList();
        const auto result = facade->setPackageSearchPaths({}, paths);
        return result || fail(result.getError().message);
    }
    const auto edit = readSettings();
    if (!edit)
        return false;
    auto general = edit->original.general;
    if (key == Key::AutoRecovery)
        general.autoRecoveryEnabled = value.toBool();
    else if (key == Key::GameDirectory)
        general.gameDirectory = value.toString();
    else if (key == Key::PitchModelPath)
        general.pitchModelPath = value.toString();
    else if (key == Key::LibreSvipPath)
        general.libreSvipPath = value.toString();
    else
        return false;
    const bool disabling =
        edit->original.general.autoRecoveryEnabled && !general.autoRecoveryEnabled;
    if (disabling) {
        const auto pending = AutoRecover::storedBackupIds();
        // A document may have published a different snapshot while the prompt was open.
        if (!confirmedIds.contains(pending)) {
            MessageDialog::confirmDestructive(
                *m_host, tr("Disable automatic recovery"),
                tr("Disabling automatic recovery deletes the %1 existing backup(s). Their "
                   "unsaved content cannot be recovered.")
                    .arg(pending.size()),
                tr("Disable and Delete"), [page = QPointer(this), key, pending] {
                    if (page)
                        page->applyGeneral(key, false, pending);
                });
            return false;
        }
    }
    const auto result = edit->facade.updateGeneral({}, general);
    if (!result)
        return fail(result.getError().message);
    if (disabling) {
        const auto remaining = DocumentWindowManager::clearRecoveryBackups(confirmedIds);
        if (!remaining.isEmpty())
            emit writeFailed(tr("Could not delete backups"), remaining.join(u'\n'), true);
    }
    emit valuesChanged();
    return true;
}

void FileDataPage::browse(Setting::Key key) {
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
        const auto filter = key == Key::PitchModelPath ? tr("ONNX Files (*.onnx);;All Files (*)")
                                                       : tr("Executable (*.exe)");
        WindowDialogs::chooseFiles(
            m_host, WindowDialogs::FileMode::OpenFile,
            QCoreApplication::translate("SettingsFileField", "Select a File"), QDir::currentPath(),
            filter, [page = QPointer(this), key](const auto &selection) {
                if (page && !selection.paths.isEmpty())
                    page->commit(key, selection.paths.first());
            });
    }
}

QStringList FileDataPage::droppedPaths(Setting::Key key, const QList<QUrl> &urls) const {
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

QString FileDataPage::cacheDescription() const {
    if (m_scanState == ScanState::Scanning)
        return tr("Scanning...");
    if (m_scanState == ScanState::Cleaning)
        return tr("Cleaning...");
    if (m_cache.files.isEmpty())
        return tr("No cache files");
    return tr("%L1 files, %2")
        .arg(m_cache.files.size())
        .arg(QLocale().formattedDataSize(m_cache.totalBytes));
}

void FileDataPage::startCacheScan() {
    if (m_scanState == ScanState::Scanning)
        return;
    m_scanState = ScanState::Scanning;
    emit valuesChanged();
    m_scanWatcher.setFuture(
        QtConcurrent::run(InferCacheUtils::scanCache, appOptions->inference()->cacheDirectory));
}

void FileDataPage::trigger(Setting::Key key) {
    if (key == Key::RecoveryFolder)
        AppAutoRecoverDirectory::openAutoRecoverDirectory();
    else if (key == Key::CacheFolder)
        QM::reveal(appOptions->inference()->cacheDirectory);
    else if (key == Key::CacheScan && m_scanState == ScanState::Ready)
        startCacheScan();
    else if (key == Key::CacheClean && m_scanState == ScanState::Ready && !m_cache.files.isEmpty())
        confirmCleanCache();
}

void FileDataPage::confirmCleanCache() {
    const auto active = InferCacheUtils::collectActiveCacheFiles();
    const auto cacheDir = appOptions->inference()->cacheDirectory;
    const auto unused = std::ranges::count_if(m_cache.files, [&](const auto &info) {
        return !active.contains(
            QFileInfo(QDir(cacheDir).filePath(info.fileName)).absoluteFilePath().toLower());
    });
    MessageDialog dialog(tr("Clean Up Cache"),
                         tr("This will delete %L1 cache file(s) not used by open projects. Files "
                            "used by undo history and current playback will be kept.")
                             .arg(unused),
                         m_host);
    dialog.addButton(tr("Cancel"), 0, DialogCommand::RejectRole);
    dialog.addAccentButton(tr("Clean Up"), 1, DialogCommand::AcceptRole);
    if (dialog.exec() != 1)
        return;
    m_scanState = ScanState::Cleaning;
    emit valuesChanged();
    auto *watcher = new QFutureWatcher<InferCacheUtils::CleanResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto result = watcher->result();
        watcher->deleteLater();
        Toast::show(tr("Cache cleaned: %1 files, %2 released")
                        .arg(result.deletedCount)
                        .arg(QLocale().formattedDataSize(result.deletedBytes)));
        startCacheScan();
    });
    watcher->setFuture(QtConcurrent::run(InferCacheUtils::cleanCache, cacheDir, active));
}
