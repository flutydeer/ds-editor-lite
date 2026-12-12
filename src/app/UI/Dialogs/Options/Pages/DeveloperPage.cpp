#include "DeveloperPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/Inference/InferEngine.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "Utils/UiLanguageManager.h"
#include <lite/Support/StringUtils.h>
#include "Utils/AppDumpDirectory.h"
#include "Utils/AppAutoRecoverDirectory.h"
#include "Utils/AppLogDirectory.h"

#include <synthrt/Core/Core/Runtime.h>
#include <synthrt/Core/Support/DisplayText.h>
#include <synthrt/SVS/SingerContrib.h>

#include <IcuWrapper/IcuWrapper.h>

#include <QMCore/qmsystem.h>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QStandardItemModel>
#include <algorithm>

namespace {
    /// Resolves a synthrt DisplayText for the UI using frontend-side ICU
    /// matching (ds-spec 2.4): the runtime keeps keys opaque and
    /// case-sensitive, candidates are matched with IcuWrapper, and the hit
    /// key (original spelling) is fetched by exact lookup. Falls back to the
    /// default text.
    QString displayText(const srt::core::DisplayText &text, const QStringList &candidates) {
        QStringList keys;
        const auto locales = text.locales();
        keys.reserve(static_cast<QStringList::size_type>(locales.size()));
        for (const auto &key : locales)
            keys.append(QString::fromStdString(key));
        for (const auto &tag : candidates) {
            const auto hit = IcuWrapper::bestMatch(tag, keys);
            if (!hit.isEmpty()) {
                if (const auto *value = text.text(hit.toStdString()))
                    return QString::fromStdString(*value);
            }
        }
        return QString::fromStdString(text.text());
    }
} // namespace

DeveloperPage::DeveloperPage(AppOptionsDialog *host)
    : OptionPageModel(host, AppOptionsGlobal::DeveloperOptions),
      m_state(new QStandardItemModel(this)) {
    refreshEngineState();
    connect(this, &OptionPageModel::labelsChanged, this, &DeveloperPage::refreshEngineState);
}

QVariantMap DeveloperPage::values() const {
    const auto *settings = appOptions->developer();
    QVariantMap result;
    for (const auto &[key, field] : AppOptionsGlobal::developerSwitches)
        result.insert(QLatin1String(key), settings->*field);
    result.insert(QLatin1String(AppOptionsGlobal::retentionKey), settings->autoRecoveryRetentionDays);
    return result;
}

QVariantMap DeveloperPage::choices() const {
    QList<int> periods{7, AppOptionsGlobal::defaultRecoveryRetentionDays, 90};
    const int current = appOptions->developer()->autoRecoveryRetentionDays;
    if (current > 0 && !periods.contains(current))
        periods.append(current);
    QVariantList entries;
    for (const int days : periods)
        entries.append(choice(days == 1 ? tr("1 day") : tr("%1 days").arg(days), days));
    entries.append(choice(tr("Keep until the size limit"), 0));
    return {{QLatin1String(AppOptionsGlobal::retentionKey), entries}};
}

bool DeveloperPage::commit(const QString &key, const QVariant &value) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return fail(snapshot.getError().message);
    auto settings = snapshot.get().developer;
    if (key == QLatin1String(AppOptionsGlobal::retentionKey)) {
        bool valid = false;
        const int days = value.toInt(&valid);
        if (!valid)
            return false;
        settings.autoRecoveryRetentionDays = days;
    } else {
        const auto *toggle = std::ranges::find_if(AppOptionsGlobal::developerSwitches,
            [&](const auto &entry) { return key == QLatin1String(entry.key); });
        if (toggle == std::end(AppOptionsGlobal::developerSwitches))
            return false;
        settings.*(toggle->field) = value.toBool();
    }
    const auto result = runtime->settings().updateDeveloper({}, settings);
    return result || fail(result.getError().message);
}

void DeveloperPage::trigger(const QString &key) {
    if (key == QStringLiteral("config"))
        QM::reveal(appOptions->configPath());
    else if (key == QStringLiteral("logs"))
        AppLogDirectory::openLogDirectory();
    else if (key == QStringLiteral("dumps"))
        AppDumpDirectory::openDumpDirectory();
    else if (key == QStringLiteral("recoveryFolder"))
        AppAutoRecoverDirectory::openAutoRecoverDirectory();
}

int DeveloperPage::keyColumnWidth() const {
    const QFontMetrics font(m_host->controlFont());
    int width = font.horizontalAdvance(tr("Key")) + 16;
    const auto visit = [&](const auto &visit, QStandardItem *item, int depth) -> void {
        for (int row = 0; row < item->rowCount(); ++row) {
            if (auto *child = item->child(row)) {
                width = std::max(width, depth * 10 + 24 + font.horizontalAdvance(child->text()));
                visit(visit, child, depth + 1);
            }
        }
    };
    visit(visit, m_state->invisibleRootItem(), 0);
    return width;
}

void DeveloperPage::refreshEngineState() {
    m_state->clear();
    m_state->setHorizontalHeaderLabels({tr("Key"), tr("Value")});

    // Root node
    auto rootItem = m_state->invisibleRootItem();

    if (inferEngine) {
        const auto fillEmpty = [](QString str_) {
            if (str_.isEmpty()) {
                return QString("<empty>");
            }
            return str_;
        };
        const auto engineInitialized = inferEngine->initialized();
        // While the engine is loading, do not walk raw Runtime internals: the
        // background initialization task may still be constructing them. Show
        // a clear not-ready state instead of borrowing those objects.
        const auto *runtime = engineInitialized ? &inferEngine->constRuntime() : nullptr;
        // TODO(Task 7): Runtime no longer exposes packagePaths()/packages().
        // Use appOptions directly; singer list will come from SynthrtEngine.
        const auto &packagePaths = appOptions->general()->packageSearchPaths;
        const auto singerCat = runtime ? runtime->moduleCategory("singer") : nullptr;
        // TODO(Task 6/7): singer category may be null until packages are opened;
        // SynthrtEngine::singers() will provide singer snapshots instead.
        const auto &singers = singerCat ? singerCat->as<srt::svs::SingerCategory>()->singers()
                                        : std::vector<srt::svs::SingerSpec *>{};

        const auto languageManager = UiLanguageManager::instance();
        const auto bcp47Candidates = languageManager ? languageManager->effectiveBcp47Candidates()
                                                     : QLocale::system().uiLanguages();
        const auto driverPath = fillEmpty(inferEngine->inferenceDriverPath());
        const auto interpreterPath = fillEmpty(inferEngine->inferenceInterpreterPath());
        const auto singerProviderPath = fillEmpty(inferEngine->singerProviderPath());
        const auto runtimePath = fillEmpty(inferEngine->inferenceRuntimePath());
        const auto configPath = fillEmpty(inferEngine->configPath());

        const QString kStringYes = tr("Yes");
        const QString kStringNo = tr("No");

        // Engine root node
        auto engineRoot = new QStandardItem(tr("engine"));
        rootItem->appendRow(engineRoot);

        // Engine initialized
        auto engineItem = new QStandardItem(tr("initialized"));
        auto engineValue = new QStandardItem(engineInitialized ? kStringYes : kStringNo);
        engineRoot->appendRow({engineItem, engineValue});

        if (!engineInitialized) {
            auto diagnosticsItem = new QStandardItem(tr("diagnostics"));
            auto diagnosticsValue =
                new QStandardItem(tr("Engine is initializing. Runtime details are unavailable."));
            engineRoot->appendRow({diagnosticsItem, diagnosticsValue});
        }

        auto enginePathRoot = new QStandardItem(tr("plugins"));

        // Inference driver path
        auto driverItem = new QStandardItem("inference driver");
        auto driverValue = new QStandardItem(driverPath);
        enginePathRoot->appendRow({driverItem, driverValue});

        // Inference interpreter path
        auto interpreterItem = new QStandardItem("inference interpreter");
        auto interpreterValue = new QStandardItem(interpreterPath);
        enginePathRoot->appendRow({interpreterItem, interpreterValue});

        // Inference runtime path
        auto runtimeItem = new QStandardItem("inference runtime");
        auto runtimeValue = new QStandardItem(runtimePath);
        enginePathRoot->appendRow({runtimeItem, runtimeValue});

        // Singer provider path
        auto singerItem = new QStandardItem("singer provider");
        auto singerValue = new QStandardItem(singerProviderPath);
        enginePathRoot->appendRow({singerItem, singerValue});

        engineRoot->appendRow(enginePathRoot);

        // Package root node
        auto packageRoot = new QStandardItem(tr("package"));
        rootItem->appendRow(packageRoot);

        // Package path
        auto packagePathRoot = new QStandardItem(tr("search paths"));
        int packagePathIndex = 0;
        for (const auto &path : std::as_const(packagePaths)) {
            auto itemKey = new QStandardItem('[' + QLocale().toString(packagePathIndex) + ']');
            auto itemValue = new QStandardItem(path);
            packagePathRoot->appendRow({itemKey, itemValue});
            ++packagePathIndex;
        }
        packageRoot->appendRow(packagePathRoot);

        // Loaded packages
        auto packageLoadedRoot = new QStandardItem(tr("loaded packages"));
        // TODO(Task 7): Runtime no longer exposes packages(). Loaded package
        // info will come from SynthrtEngine::singers() snapshots.
        packageRoot->appendRow(packageLoadedRoot);

        // Loaded singers
        auto singerLoadedRoot = new QStandardItem(tr("loaded singers"));
        for (const auto singer : std::as_const(singers)) {
            if (!singer) {
                continue;
            }
            const auto singerId = QString::fromUtf8(singer->id());
            // API levels are stable protocol identifiers, not localized quantities.
            const auto singerLevel = QString::number(singer->apiLevel());
            const auto singerName = displayText(singer->name(), bcp47Candidates);
            const auto singerArch = QString::fromUtf8(singer->className());
            const auto singerPath = StringUtils::path_to_qstr(singer->path());
            const auto singerImports = singer->imports();

            auto currentSingerRoot = new QStandardItem(singerName + " (" + singerId + ')');
            currentSingerRoot->appendRow({
                new QStandardItem(tr("id")),
                new QStandardItem(singerId),
            });
            currentSingerRoot->appendRow({
                new QStandardItem(tr("name")),
                new QStandardItem(singerName),
            });
            currentSingerRoot->appendRow({
                new QStandardItem(tr("api level")),
                new QStandardItem(singerLevel),
            });
            currentSingerRoot->appendRow({
                new QStandardItem(tr("architecture")),
                new QStandardItem(singerArch),
            });
            currentSingerRoot->appendRow({
                new QStandardItem(tr("path")),
                new QStandardItem(singerPath),
            });
            auto inferenceRoot = new QStandardItem(tr("inferences"));
            for (const auto &singerImport : std::as_const(singerImports)) {
                const auto inference = singerImport.inference();
                if (!inference) {
                    continue;
                }
                const auto inferenceName = displayText(inference->name(), bcp47Candidates);
                const auto inferenceClassName = QString::fromUtf8(inference->className());
                // API levels are stable protocol identifiers, not localized quantities.
                const auto inferenceLevel = QString::number(inference->apiLevel());
                const auto inferencePath = StringUtils::path_to_qstr(inference->path());
                auto currentInferenceRoot = new QStandardItem(inferenceName);
                currentInferenceRoot->appendRow({
                    new QStandardItem(tr("name")),
                    new QStandardItem(inferenceName),
                });
                currentInferenceRoot->appendRow({
                    new QStandardItem(tr("class name")),
                    new QStandardItem(inferenceClassName),
                });
                currentInferenceRoot->appendRow({
                    new QStandardItem(tr("api level")),
                    new QStandardItem(inferenceLevel),
                });
                currentInferenceRoot->appendRow({
                    new QStandardItem(tr("path")),
                    new QStandardItem(inferencePath),
                });
                inferenceRoot->appendRow(currentInferenceRoot);
            }
            currentSingerRoot->appendRow(inferenceRoot);
            singerLoadedRoot->appendRow(currentSingerRoot);
        }
        packageRoot->appendRow(singerLoadedRoot);
    } else {
        // Engine root node
        auto engineRoot = new QStandardItem(tr("engine"));
        rootItem->appendRow(engineRoot);
        // Engine initialized
        auto engineItem = new QStandardItem(tr("initialized"));
        auto engineValue = new QStandardItem(tr("InferEngine is not created (null pointer)"));
        engineRoot->appendRow({engineItem, engineValue});
    }
}
