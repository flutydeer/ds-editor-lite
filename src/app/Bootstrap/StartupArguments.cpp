#include "StartupArguments.h"
#include "Model/AppOptions/Options/GraphicsBackend.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <utility>

namespace StartupArguments {

    namespace {

        ParsedArguments fail(ParsedArguments result, const ParseErrorCode code,
                             const QString &option, const QString &message) {
            result.error = ParseError{code, option, message};
            return result;
        }

        QString absoluteProjectPath(const QString &path, const QString &workingDirectory) {
            const QFileInfo info(path);
            if (info.isAbsolute())
                return QDir::cleanPath(info.absoluteFilePath());
            const QDir baseDirectory(workingDirectory.isEmpty() ? QDir::currentPath()
                                                                : workingDirectory);
            return QDir::cleanPath(baseDirectory.absoluteFilePath(path));
        }

    } // namespace

    bool AutomationOverrides::isEmpty() const {
        return !mcpEnabled && !rpcEnabled && !controlPort && !controlLevel;
    }

    bool ParsedArguments::isValid() const {
        return !error.has_value();
    }

    AppHostMode preparseHostMode(const int argc, char *argv[]) {
        for (int index = 1; index < argc; ++index) {
            const auto argument = QString::fromLocal8Bit(argv[index]);
            if (argument == QStringLiteral("--"))
                break;
            if (argument == QStringLiteral("--headless"))
                return AppHostMode::Headless;
        }
        return AppHostMode::Gui;
    }

    ParsedArguments parseArguments(const QStringList &arguments, const QString &workingDirectory) {
        ParsedArguments result;
        result.projectFilePaths.reserve(arguments.size());
        bool positionalOnly = false;
        const auto graphicsOption = QStringLiteral("--graphics-backend");

        for (qsizetype index = 0; index < arguments.size(); ++index) {
            const auto argument = arguments.at(index);
            if (argument.isEmpty())
                continue;

            if (positionalOnly || !argument.startsWith(QLatin1Char('-'))) {
                result.projectFilePaths.append(absoluteProjectPath(argument, workingDirectory));
                continue;
            }
            if (argument == QStringLiteral("--")) {
                positionalOnly = true;
                continue;
            }

            if (argument == QStringLiteral("--headless")) {
                result.hostMode = AppHostMode::Headless;
                continue;
            }

            if (argument == QStringLiteral("--mcp") || argument == QStringLiteral("--no-mcp") ||
                argument == QStringLiteral("--rpc") || argument == QStringLiteral("--no-rpc")) {
                const auto rpc = argument.endsWith(QStringLiteral("rpc"));
                const auto enabled = !argument.startsWith(QStringLiteral("--no-"));
                auto &enabledOverride =
                    rpc ? result.automation.rpcEnabled : result.automation.mcpEnabled;
                if (enabledOverride && *enabledOverride != enabled) {
                    return fail(std::move(result), ParseErrorCode::ConflictingOptions, argument,
                                QStringLiteral("Options --%1 and --no-%1 cannot be used together.")
                                    .arg(rpc ? QStringLiteral("rpc") : QStringLiteral("mcp")));
                }
                enabledOverride = enabled;
                continue;
            }

            const auto readValue = [&](const QString &option) -> std::optional<QString> {
                const auto attachedPrefix = option + QLatin1Char('=');
                if (argument.startsWith(attachedPrefix))
                    return argument.mid(attachedPrefix.size());
                if (argument != option)
                    return std::nullopt;
                if (index + 1 >= arguments.size() || arguments.at(index + 1).startsWith("--"))
                    return QString{};
                return arguments.at(++index);
            };

            if (const auto value = readValue(graphicsOption)) {
                if (value->isEmpty()) {
                    return fail(std::move(result), ParseErrorCode::MissingValue, graphicsOption,
                                QStringLiteral("Option %1 requires a value.").arg(graphicsOption));
                }
                const auto backend = GraphicsBackends::fromId(*value);
                if (!backend) {
                    QStringList ids;
                    for (const auto &choice : GraphicsBackends::choices)
                        ids.append(choice.id.toString());
                    return fail(std::move(result), ParseErrorCode::InvalidValue, graphicsOption,
                                QStringLiteral("Invalid backend \"%1\". Expected one of %2.")
                                    .arg(*value, ids.join(QStringLiteral(", "))));
                }
                if (result.graphicsBackend && result.graphicsBackend != backend) {
                    return fail(std::move(result), ParseErrorCode::ConflictingOptions,
                                graphicsOption, QStringLiteral("Conflicting graphics backends."));
                }
                result.graphicsBackend = backend;
                continue;
            }

            if (const auto value = readValue(QStringLiteral("--control-port"))) {
                if (value->isEmpty()) {
                    return fail(std::move(result), ParseErrorCode::MissingValue,
                                QStringLiteral("--control-port"),
                                QStringLiteral("Option --control-port requires a value."));
                }
                static const QRegularExpression decimalInteger(QStringLiteral("^[0-9]+$"));
                bool converted = false;
                const auto port = value->toUInt(&converted, 10);
                if (!converted || !decimalInteger.match(*value).hasMatch() || port < 1 ||
                    port > 65535) {
                    return fail(
                        std::move(result), ParseErrorCode::InvalidValue,
                        QStringLiteral("--control-port"),
                        QStringLiteral("Invalid value for --control-port: \"%1\"; expected an "
                                       "integer from 1 to 65535.")
                            .arg(*value));
                }
                const auto parsedPort = static_cast<quint16>(port);
                if (result.automation.controlPort && *result.automation.controlPort != parsedPort) {
                    return fail(
                        std::move(result), ParseErrorCode::ConflictingOptions,
                        QStringLiteral("--control-port"),
                        QStringLiteral("Conflicting values were provided for --control-port."));
                }
                result.automation.controlPort = parsedPort;
                continue;
            }

            if (const auto value = readValue(QStringLiteral("--control-level"))) {
                if (value->isEmpty()) {
                    return fail(std::move(result), ParseErrorCode::MissingValue,
                                QStringLiteral("--control-level"),
                                QStringLiteral("Option --control-level requires a value."));
                }
                const auto level = AutomationOption::controlLevelFromString(*value);
                if (!level) {
                    return fail(std::move(result), ParseErrorCode::InvalidValue,
                                QStringLiteral("--control-level"),
                                QStringLiteral("Invalid value for --control-level: \"%1\"; "
                                               "expected l1, l2, l3, or custom.")
                                    .arg(*value));
                }
                if (result.automation.controlLevel && *result.automation.controlLevel != *level) {
                    return fail(
                        std::move(result), ParseErrorCode::ConflictingOptions,
                        QStringLiteral("--control-level"),
                        QStringLiteral("Conflicting values were provided for --control-level."));
                }
                result.automation.controlLevel = *level;
                continue;
            }

            return fail(std::move(result), ParseErrorCode::UnknownOption, argument,
                        QStringLiteral("Unknown option: %1.").arg(argument));
        }

        if (result.graphicsBackend && result.hostMode == AppHostMode::Headless) {
            return fail(std::move(result), ParseErrorCode::ConflictingOptions, graphicsOption,
                        QStringLiteral("A graphics backend cannot be selected with --headless."));
        }
        return result;
    }

    ParsedArguments parseApplicationArguments() {
        static const auto result = parseArguments(QCoreApplication::arguments().mid(1));
        return result;
    }

    EffectiveAutomationConfig effectiveAutomationConfig(const AutomationOption &persisted,
                                                        const AutomationOverrides &overrides) {
        EffectiveAutomationConfig result;
        result.mcpEnabled = persisted.mcpEnabled;
        result.rpcEnabled = persisted.rpcEnabled;
        result.controlPort = persisted.controlPort;
        result.controlLevel = persisted.controlLevel;

        if (overrides.mcpEnabled) {
            result.mcpEnabled = *overrides.mcpEnabled;
            result.mcpEnabledSource = ConfigSource::CommandLine;
        }
        if (overrides.rpcEnabled) {
            result.rpcEnabled = *overrides.rpcEnabled;
            result.rpcEnabledSource = ConfigSource::CommandLine;
        }
        if (overrides.controlPort) {
            result.controlPort = *overrides.controlPort;
            result.controlPortSource = ConfigSource::CommandLine;
        }
        if (overrides.controlLevel) {
            result.controlLevel = *overrides.controlLevel;
            result.controlLevelSource = ConfigSource::CommandLine;
        }
        return result;
    }

    QStringList projectFilePaths() {
        return parseApplicationArguments().projectFilePaths;
    }

} // namespace StartupArguments
