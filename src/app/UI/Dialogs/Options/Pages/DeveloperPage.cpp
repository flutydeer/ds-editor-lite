#include "DeveloperPage.h"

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

    QStandardItem *appendStateRow(QStandardItem *parent, const QString &key,
                                  const QString &value = {}) {
        // TreeView needs a valid model index in both columns, including group rows.
        auto *item = new QStandardItem(key);
        parent->appendRow({item, new QStandardItem(value)});
        return item;
    }
} // namespace

DeveloperPage::DeveloperPage(AppOptionsDialog *host)
    : OptionPageModel(host, AppOptionsGlobal::DeveloperOptions),
      m_state(new QStandardItemModel(this)) {
    refreshEngineState();
    connect(this, &OptionPageModel::labelsChanged, this, &DeveloperPage::refreshEngineState);
}

OptionValues DeveloperPage::values() const {
    const auto *settings = appOptions->developer();
    OptionValues result;
    for (const auto &option : DeveloperOption::switches)
        result.insert(option.key, settings->*(option.field));
    result.insert(Key::AutoRecoveryRetentionDays, settings->autoRecoveryRetentionDays);
    return result;
}

OptionChoices DeveloperPage::choices() const {
    QList<int> periods{7, AppOptionsGlobal::defaultRecoveryRetentionDays, 90};
    const int current = appOptions->developer()->autoRecoveryRetentionDays;
    if (current > 0 && !periods.contains(current))
        periods.append(current);
    OptionChoiceList entries;
    for (const int days : periods)
        entries.append(choice(days == 1 ? tr("1 day") : tr("%1 days").arg(days), days));
    entries.append(choice(tr("Keep until the size limit"), 0));
    return {{Key::AutoRecoveryRetentionDays, entries}};
}

bool DeveloperPage::commit(Setting::Key key, const QVariant &value) {
    const auto edit = readSettings();
    if (!edit)
        return false;
    auto settings = edit->original.developer;
    if (key == Key::AutoRecoveryRetentionDays) {
        bool valid = false;
        const int days = value.toInt(&valid);
        if (!valid)
            return false;
        settings.autoRecoveryRetentionDays = days;
    } else {
        const auto *toggle = std::ranges::find(DeveloperOption::switches, key,
                                                &DeveloperOption::Switch::key);
        if (toggle == std::end(DeveloperOption::switches))
            return false;
        settings.*(toggle->field) = value.toBool();
    }
    const auto result = edit->facade.updateDeveloper({}, settings);
    return result || fail(result.getError().message);
}

void DeveloperPage::trigger(Setting::Key key) {
    if (key == Key::Config)
        QM::reveal(appOptions->configPath());
    else if (key == Key::Logs)
        AppLogDirectory::openLogDirectory();
    else if (key == Key::Dumps)
        AppDumpDirectory::openDumpDirectory();
    else if (key == Key::RecoveryFolder)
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

    // Publish each complete subtree in one insertion, regardless of the singer count.
    QStandardItem root;
    auto *engineRoot = appendStateRow(&root, tr("engine"));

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

        appendStateRow(engineRoot, tr("initialized"), engineInitialized ? kStringYes : kStringNo);

        if (!engineInitialized) {
            appendStateRow(engineRoot, tr("diagnostics"),
                           tr("Engine is initializing. Runtime details are unavailable."));
        }

        auto *enginePathRoot = appendStateRow(engineRoot, tr("plugins"));
        appendStateRow(enginePathRoot, "inference driver", driverPath);
        appendStateRow(enginePathRoot, "inference interpreter", interpreterPath);
        appendStateRow(enginePathRoot, "inference runtime", runtimePath);
        appendStateRow(enginePathRoot, "singer provider", singerProviderPath);

        auto *packageRoot = appendStateRow(&root, tr("package"));
        auto *packagePathRoot = appendStateRow(packageRoot, tr("search paths"));
        int packagePathIndex = 0;
        for (const auto &path : std::as_const(packagePaths)) {
            const auto key = '[' + QLocale().toString(packagePathIndex++) + ']';
            appendStateRow(packagePathRoot, key, path);
        }

        // TODO(Task 7): Runtime no longer exposes packages(). Loaded package
        // info will come from SynthrtEngine::singers() snapshots.
        appendStateRow(packageRoot, tr("loaded packages"));

        auto *singerLoadedRoot = appendStateRow(packageRoot, tr("loaded singers"));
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

            auto *currentSingerRoot =
                appendStateRow(singerLoadedRoot, singerName + " (" + singerId + ')');
            appendStateRow(currentSingerRoot, tr("id"), singerId);
            appendStateRow(currentSingerRoot, tr("name"), singerName);
            appendStateRow(currentSingerRoot, tr("api level"), singerLevel);
            appendStateRow(currentSingerRoot, tr("architecture"), singerArch);
            appendStateRow(currentSingerRoot, tr("path"), singerPath);
            auto *inferenceRoot = appendStateRow(currentSingerRoot, tr("inferences"));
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
                auto *currentInferenceRoot = appendStateRow(inferenceRoot, inferenceName);
                appendStateRow(currentInferenceRoot, tr("name"), inferenceName);
                appendStateRow(currentInferenceRoot, tr("class name"), inferenceClassName);
                appendStateRow(currentInferenceRoot, tr("api level"), inferenceLevel);
                appendStateRow(currentInferenceRoot, tr("path"), inferencePath);
            }
        }
    } else {
        appendStateRow(engineRoot, tr("initialized"),
                       tr("InferEngine is not created (null pointer)"));
    }
    while (root.rowCount() > 0)
        m_state->appendRow(root.takeRow(0));
}
