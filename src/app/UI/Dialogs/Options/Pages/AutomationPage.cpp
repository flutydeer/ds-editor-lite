#include "AutomationPage.h"

#include "Automation/Mcp/McpClientConfiguration.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/AutomationWire/PublicToolContract.h>
#include <lite/AutomationWire/OpenRpc.h>
#include <lite/ProductMetadata.h>
#include <lite/GUI/Controls/Toast.h>
#include <QClipboard>
#include <QCoreApplication>
#include <QDynamicPropertyChangeEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSValue>
#include <algorithm>

AutomationPage::AutomationPage(AppOptionsDialog *host)
    : OptionPageModel(host, AppOptionsGlobal::Automation) {
    const auto arguments = StartupArguments::parseApplicationArguments();
    if (arguments.isValid())
        m_overrides = arguments.automation;
    qApp->installEventFilter(this);
}

StartupArguments::EffectiveAutomationConfig AutomationPage::effective() const {
    return StartupArguments::effectiveAutomationConfig(*appOptions->automation(), m_overrides);
}

void AutomationPage::setCustomPermissionOperationIds(QStringList ids) {
    ids.removeDuplicates();
    ids.removeIf([](const QString &id) {
        const auto *contract = AutomationWire::findPublicTool(id);
        return !contract || contract->category.isEmpty() ||
               contract->minimumControlLevel == AutomationWire::ControlLevel::L0;
    });
    if (ids == m_operations)
        return;
    m_operations = std::move(ids);
    m_categoryOrder.clear();
    m_categoryTools.clear();
    m_intrinsic.clear();
    const auto append = [this](const QString &id, const QString &category) {
        if (!m_categoryTools.contains(category))
            m_categoryOrder.append(category);
        m_categoryTools[category].append(id);
    };
    for (const auto &contract : AutomationWire::publicToolContracts()) {
        if (contract.minimumControlLevel == AutomationWire::ControlLevel::L0 &&
            !contract.category.isEmpty()) {
            m_intrinsic.insert(contract.operationId);
            append(contract.operationId, contract.category);
        }
    }
    for (const auto &id : m_operations)
        append(id, AutomationWire::findPublicTool(id)->category);
    emit labelsChanged();
    emit valuesChanged();
}

QString AutomationPage::settingDescription(const QString &description,
                                           const StartupArguments::ConfigSource source) const {
    if (source == StartupArguments::ConfigSource::Persisted)
        return description;
    const auto overrideNote = tr("Overridden and locked by a command-line argument");
    return description.isEmpty() ? overrideNote : tr("%1 (%2)").arg(description, overrideNote);
}

QString AutomationPage::categoryDisplayName(const QString &category) const {
    if (category == QStringLiteral("application"))
        return tr("Application");
    if (category == QStringLiteral("automation"))
        return tr("Automation");
    if (category == QStringLiteral("documents"))
        return tr("Documents");
    if (category == QStringLiteral("project"))
        return tr("Project");
    if (category == QStringLiteral("notes"))
        return tr("Notes");
    if (category == QStringLiteral("parameters"))
        return tr("Parameters");
    if (category == QStringLiteral("timeline"))
        return tr("Timeline");
    if (category == QStringLiteral("history"))
        return tr("History");
    if (category == QStringLiteral("voices"))
        return tr("Voices");
    if (category == QStringLiteral("tracks"))
        return tr("Tracks");
    if (category == QStringLiteral("bus"))
        return tr("Bus");
    if (category == QStringLiteral("clips"))
        return tr("Clips");
    if (category == QStringLiteral("speaker_mix"))
        return tr("Speaker Mix");
    if (category == QStringLiteral("tempos"))
        return tr("Tempos");
    if (category == QStringLiteral("time_signatures"))
        return tr("Time Signatures");
    if (category == QStringLiteral("master"))
        return tr("Master");
    if (category == QStringLiteral("formats"))
        return tr("Formats");
    if (category == QStringLiteral("audio_clips"))
        return tr("Audio Clips");
    if (category == QStringLiteral("exports"))
        return tr("Exports");
    if (category == QStringLiteral("extract"))
        return tr("Extraction");
    if (category == QStringLiteral("inference"))
        return tr("Inference");
    if (category == QStringLiteral("tasks"))
        return tr("Tasks");
    if (category == QStringLiteral("playback"))
        return tr("Playback");
    if (category == QStringLiteral("workspace"))
        return tr("Workspace");
    if (category == QStringLiteral("track_panel"))
        return tr("Track Panel");
    if (category == QStringLiteral("clip_editor"))
        return tr("Clip Editor");
    if (category == QStringLiteral("settings"))
        return tr("Settings");
    if (category == QStringLiteral("packages"))
        return tr("Packages");
    if (category == QStringLiteral("lyric_rules"))
        return tr("Lyric Rules");
    return category;
}

QString AutomationPage::runtimeStateDescription(const QString &state) const {
    if (state == QStringLiteral("editor_starting"))
        return tr("Editor starting");
    if (state == QStringLiteral("server_disabled"))
        return tr("Server disabled");
    if (state == QStringLiteral("server_starting"))
        return tr("Server starting");
    if (state == QStringLiteral("server_ready"))
        return tr("Server ready");
    if (state == QStringLiteral("server_stopping"))
        return tr("Server stopping");
    if (state == QStringLiteral("editor_stopping"))
        return tr("Editor stopping");
    if (state == QStringLiteral("error"))
        return tr("Error");
    return state;
}

bool AutomationPage::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange) {
        const auto property = static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName();
        using namespace Automation::AutomationRuntimeStatus;
        if (property == StateProperty || property == EndpointProperty || property == ErrorProperty)
            emit valuesChanged();
    }
    return QObject::eventFilter(watched, event);
}

QVariantList AutomationPage::groups() const {
    QVariantList result;
    if (m_operations.isEmpty())
        return result;
    for (const auto &name : m_categoryOrder) {
        QVariantList tools;
        int editable = 0;
        for (const auto &id : m_categoryTools.value(name)) {
            const bool intrinsic = m_intrinsic.contains(id);
            tools.append(QVariantMap{
                {"id",        id       },
                {"intrinsic", intrinsic}
            });
            if (!intrinsic)
                ++editable;
        }
        result.append(QVariantMap{
            {"id",       name                     },
            {"name",     categoryDisplayName(name)},
            {"tools",    tools                    },
            {"editable", editable                 }
        });
    }
    return result;
}

OptionValues AutomationPage::values() const {
    using Source = StartupArguments::ConfigSource;
    const auto config = effective();
    const auto *option = appOptions->automation();
    const auto state =
        qApp->property(Automation::AutomationRuntimeStatus::StateProperty).toString();
    const auto error =
        qApp->property(Automation::AutomationRuntimeStatus::ErrorProperty).toString();
    OptionValues result{
        {Key::Mcp, config.mcpEnabled},
        {Key::Rpc, config.rpcEnabled},
        {Key::Port, config.controlPort},
        {Key::Level, int(config.controlLevel)},
        {Key::McpEditable, config.mcpEnabledSource == Source::Persisted},
        {Key::RpcEditable, config.rpcEnabledSource == Source::Persisted},
        {Key::PortEditable, config.controlPortSource == Source::Persisted},
        {Key::LevelEditable, config.controlLevelSource == Source::Persisted},
        {Key::CanImport, config.controlLevel != AutomationOption::ControlLevel::Custom},
        {Key::McpHelp, settingDescription({}, config.mcpEnabledSource)},
        {Key::RpcHelp, settingDescription({}, config.rpcEnabledSource)},
        {Key::PortHelp, settingDescription({}, config.controlPortSource)},
        {Key::LevelHelp, settingDescription(tr("Determines which tools clients can access"),
         config.controlLevelSource)},
        {Key::Roots, m_invalidRoots.value_or(option->accessRoots)},
        {Key::RootsHelp, m_rootsError.isEmpty()
                          ? tr("Limits automation file access, such as opening, importing, saving, "
                               "and exporting, to the listed folders")
                          : m_rootsError},
        {Key::State, state.isEmpty() ? tr("Not initialized") : runtimeStateDescription(state)},
        {Key::LastError, error}
    };
    QVariantMap toolStates, groupStates, groupTitles;
    int allEnabled = 0;
    for (const auto &category : m_categoryOrder) {
        const auto &tools = m_categoryTools[category];
        int enabled = 0;
        int configurable = 0;
        int enabledConfigurable = 0;
        for (const auto &id : tools) {
            const bool intrinsic = m_intrinsic.contains(id);
            const bool on = intrinsic || option->customPermissionEnabled(id);
            if (!intrinsic) {
                ++configurable;
                enabledConfigurable += on;
                allEnabled += on;
            }
            enabled += on;
            toolStates.insert(id, on);
        }
        groupStates.insert(category, !configurable || enabledConfigurable > 0);
        groupTitles.insert(category, tr("%1 (%L2/%L3 enabled)")
                                         .arg(categoryDisplayName(category))
                                         .arg(enabled)
                                         .arg(tools.size()));
    }
    result.insert(Key::ToolStates, toolStates);
    result.insert(Key::GroupStates, groupStates);
    result.insert(Key::GroupTitles, groupTitles);
    result.insert(Key::Summary,
                  tr("%L1/%L2 enabled").arg(allEnabled).arg(m_operations.size()));
    return result;
}

OptionValues AutomationPage::choices() const {
    using Level = AutomationOption::ControlLevel;
    return {
        {Key::Level, QVariantList{choice(tr("L1 - Basic Editing"), int(Level::L1)),
                               choice(tr("L2 - Complete Creation"), int(Level::L2)),
                               choice(tr("L3 - Advanced Control"), int(Level::L3)),
                               choice(tr("Custom"), int(Level::Custom))}}
    };
}

QString AutomationPage::connectionDescription() const {
    return tr("Starts %1 and discovers this editor automatically")
        .arg(QString::fromLatin1(LiteProductMetadata::ConnectorProductName));
}

QString AutomationPage::currentMcpEndpoint() const {
    const auto live =
        qApp->property(Automation::AutomationRuntimeStatus::EndpointProperty).toString();
    return live.isEmpty() ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(effective().controlPort)
                          : live;
}

bool AutomationPage::persist(const AutomationOption &next) {
    auto *stored = appOptions->automation();
    const auto previous = *stored;
    *stored = next;
    if (appOptions->saveAndNotify(AppOptionsGlobal::Automation)) {
        emit valuesChanged();
        return true;
    }
    *stored = previous;
    return fail(QCoreApplication::translate("AppOptionsDialog", "Could not save settings."));
}

bool AutomationPage::commit(Setting::Key key, const QVariant &value) {
    using Source = StartupArguments::ConfigSource;
    const auto config = effective();
    auto next = *appOptions->automation();
    if (key == Key::Mcp && config.mcpEnabledSource == Source::Persisted)
        next.mcpEnabled = value.toBool();
    else if (key == Key::Rpc && config.rpcEnabledSource == Source::Persisted)
        next.rpcEnabled = value.toBool();
    else if (key == Key::Port && config.controlPortSource == Source::Persisted &&
             value.toInt() >= 1 && value.toInt() <= 65535)
        next.controlPort = quint16(value.toInt());
    else if (key == Key::Level && config.controlLevelSource == Source::Persisted &&
             value.toInt() >= int(AutomationOption::ControlLevel::L1) &&
             value.toInt() <= int(AutomationOption::ControlLevel::Custom))
        next.controlLevel = static_cast<AutomationOption::ControlLevel>(value.toInt());
    else if (key == Key::Roots) {
        const auto paths = value.metaType() == QMetaType::fromType<QJSValue>()
                               ? value.value<QJSValue>().toVariant().toStringList()
                               : value.toStringList();
        QStringList roots, invalid;
        for (const auto &path : paths) {
            if (path.trimmed().isEmpty())
                continue;
            const QFileInfo info(path.trimmed());
            const auto canonical = info.isDir() ? info.canonicalFilePath() : QString{};
            if (canonical.isEmpty())
                invalid.append(path.trimmed());
            else if (!roots.contains(canonical))
                roots.append(canonical);
        }
        if (!invalid.isEmpty()) {
            m_invalidRoots = paths;
            m_rootsError = tr("Not saved because a folder is missing or invalid: %1")
                               .arg(invalid.join(QStringLiteral(", ")));
            emit valuesChanged();
            return false;
        }
        m_invalidRoots.reset();
        m_rootsError.clear();
        next.accessRoots = roots;
    } else {
        return false;
    }
    return persist(next);
}

bool AutomationPage::setToolEnabled(const QString &id, bool enabled) {
    if (!m_operations.contains(id))
        return false;
    auto next = *appOptions->automation();
    next.setCustomPermissionEnabled(id, enabled);
    return persist(next);
}

bool AutomationPage::setGroupEnabled(const QString &category, bool enabled) {
    const auto tools = m_categoryTools.constFind(category);
    if (tools == m_categoryTools.cend())
        return false;
    auto next = *appOptions->automation();
    for (const auto &id : tools.value()) {
        if (!m_intrinsic.contains(id))
            next.setCustomPermissionEnabled(id, enabled);
    }
    return persist(next);
}

void AutomationPage::trigger(Setting::Key key) {
    if (key == Key::Randomize) {
        commit(Key::Port,
               AutomationOption::generateRandomControlPort(effective().controlPort));
        return;
    }
    const auto level = effective().controlLevel;
    if (key == Key::Import) {
        const auto wire =
            AutomationWire::controlLevelFromName(AutomationOption::controlLevelToString(level));
        if (!wire || *wire == AutomationWire::ControlLevel::Custom)
            return;
        auto next = *appOptions->automation();
        next.customPermissions.clear();
        for (const auto &id : m_operations) {
            const auto *contract = AutomationWire::findPublicTool(id);
            next.setCustomPermissionEnabled(
                id,
                contract && AutomationWire::presetIncludes(*wire, contract->minimumControlLevel));
        }
        persist(next);
        return;
    }
    QString text, message;
    if (key == Key::Stdio) {
        QStringList allowed;
        if (level == AutomationOption::ControlLevel::Custom) {
            const auto *option = appOptions->automation();
            for (const auto &id : m_operations)
                if (option->customPermissionEnabled(id))
                    allowed.append(id);
        }
        using namespace Automation::McpClientConfiguration;
        text = stdioJson(connectorExecutablePath(QCoreApplication::applicationDirPath()),
                         connectorArguments(level, allowed));
        message = tr("STDIO configuration copied");
    } else if (key == Key::HttpConfig) {
        text = Automation::McpClientConfiguration::streamableHttpJson(currentMcpEndpoint());
        message = tr("Streamable HTTP configuration copied");
    } else if (key == Key::HttpEndpoint) {
        text = currentMcpEndpoint();
        message = tr("Endpoint copied");
    } else if (key == Key::RpcEndpoint || key == Key::Description) {
        const bool description = key == Key::Description;
        QUrl url(currentMcpEndpoint());
        url.setPath(QString::fromLatin1(description ? AutomationWire::OpenRpcDocumentPath
                                                    : AutomationWire::NativeRpcPath));
        text = url.toString();
        message = description ? tr("API description URL copied") : tr("Endpoint copied");
    } else {
        return;
    }
    QGuiApplication::clipboard()->setText(text);
    Toast::show(message);
}
