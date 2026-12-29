#include "tst_application_gui.h"
#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/EditorAutomationRuntimeStatus.h"
#include "Automation/Mcp/EditorMcpController.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Bootstrap/SingleInstanceCoordinator.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/AutomationPage.h"
#include "UI/Dialogs/Options/Pages/DeveloperPage.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/AutomationWire/McpProtocol.h>
#include <lite/Support/JsonUtils.h>

#include <QAction>
#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSValue>
#include <QJsonObject>
#include <QKeySequence>
#include "UI/Utils/QuickMenu.h"
#include <QLocale>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QScopedPointer>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;
using TestSupport::optionPaths;
using TestSupport::readSavedOptions;

namespace {
    void editAccessRoot(AppOptionsDialog &panel, const QString &path) {
        auto *row = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRootsRow0"));
        QVERIFY(row);
        TestSupport::clickSetting(panel, row);
        if (QTest::currentTestFailed())
            return;
        const auto position = TestSupport::visibleSettingBounds(*row).center().toPoint();
        QTest::mouseDClick(&panel, Qt::LeftButton, {}, position);
        QTest::mouseRelease(&panel, Qt::LeftButton, {}, position);
        QQuickItem *editor = nullptr;
        QTRY_VERIFY((editor = TestSupport::settingsItem(panel.bodyItem(),
                                                       QStringLiteral("automationAccessRootsEdit"))) &&
                    editor->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        TestSupport::typeSettingText(panel, path);
        QCOMPARE(editor->property("text").toString(), path);
        QTest::keyClick(&panel, Qt::Key_Return);
    }
}

void ApplicationGuiTests::automationAccessInputsPersistAndRejectMissingFolders() {
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    const auto initialRoot = dataRoot.filePath(QStringLiteral("initial-access"));
    const auto selectedRoot = dataRoot.filePath(QStringLiteral("selected-access"));
    const auto missingRoot = dataRoot.filePath(QStringLiteral("missing-access"));
    QVERIFY(QDir().mkpath(initialRoot));
    QVERIFY(QDir().mkpath(selectedRoot));
    appOptions->automation()->accessRoots = {initialRoot};
    appOptions->automation()->controlLevel = AutomationOption::ControlLevel::L1;
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto savedRoots = appOptions->automation()->accessRoots;

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        auto *level = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationControlLevel"));
        auto *paths = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRoots"));
        QVERIFY(level);
        QVERIFY(paths);
        TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::L3)));
        QCOMPARE(appOptions->automation()->controlLevel, AutomationOption::ControlLevel::L3);
        QCOMPARE(level->property("selectedValue").toInt(),
                 static_cast<int>(AutomationOption::ControlLevel::L3));

        editAccessRoot(panel, missingRoot);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->automation()->accessRoots, savedRoots);
        QCOMPARE(optionPaths(paths), QStringList{missingRoot});
        auto *warning = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("automationAccessRootsDescription"));
        QVERIFY(warning && warning->isVisible() && warning->property("text").toString().contains(missingRoot));

        editAccessRoot(panel, selectedRoot);
        if (QTest::currentTestFailed())
            return;
        const auto canonicalRoot = QFileInfo(selectedRoot).canonicalFilePath();
        QCOMPARE(appOptions->automation()->accessRoots, QStringList{canonicalRoot});
        QCOMPARE(optionPaths(paths), QStringList{canonicalRoot});
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto automation = saved.value(QStringLiteral("automation")).toObject();
        QCOMPARE(automation.value(QStringLiteral("controlLevel")).toString(), QStringLiteral("l3"));
        QCOMPARE(automation.value(QStringLiteral("accessRoots")).toArray(),
                 QJsonArray{canonicalRoot});
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto *level = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("automationControlLevel"));
    auto *paths = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("automationAccessRoots"));
    QVERIFY(level);
    QVERIFY(paths);
    QCOMPARE(level->property("selectedValue").toInt(), static_cast<int>(AutomationOption::ControlLevel::L3));
    QCOMPARE(optionPaths(paths), QStringList{QFileInfo(selectedRoot).canonicalFilePath()});
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationCustomToolsetInputsPersistAndExportPermissions() {
    const auto original = *appOptions->automation();
    const auto restore = qScopeGuard([&] {
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    auto *option = appOptions->automation();
    option->controlLevel = AutomationOption::ControlLevel::L1;
    option->customPermissions.clear();
    QVERIFY(appOptions->saveAndNotify(AppOptionsGlobal::Automation));
    const auto before = context->m_coreRuntime->documentVersion();
    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Automation);
        if (QTest::currentTestFailed())
            return;
        const auto control = [&](const QString &name) { return TestSupport::settingsItem(panel.bodyItem(), name); };
        auto *open = control("automationOpenToolsetButton");
        TestSupport::clickSetting(panel, open);
        if (QTest::currentTestFailed())
            return;
        // The intrinsic L0 layer is listed for reference only: always on, not
        // switchable, and never written to the custom permission set.
        TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomToolGroupExpand_application")));
        for (const auto &intrinsicId :
             {QStringLiteral("application.get_info"), QStringLiteral("application.get_status"),
              QStringLiteral("application.request_exit"),
              QStringLiteral("application.request_restart")}) {
            auto *intrinsic = control(QStringLiteral("automationCustomTool_%1").arg(intrinsicId));
            QVERIFY(intrinsic);
            QVERIFY(intrinsic->property("checked").toBool());
            QVERIFY(!intrinsic->isEnabled());
            QVERIFY(!option->customPermissionEnabled(intrinsicId));
        }
        auto *expand = control("automationCustomToolGroupExpand_tracks");
        auto *group = control("automationCustomToolGroupSwitch_tracks");
        auto *back = control("automationCloseToolsetButton");
        QVERIFY(group && expand && back);
        QVERIFY(!group->property("checked").toBool());
        QVERIFY(!control("automationCustomTool_tracks.rename"));
        TestSupport::clickSetting(panel, expand);
        auto *rename = control("automationCustomTool_tracks.rename");
        auto *list = control("automationCustomTool_tracks.list");
        QVERIFY(rename && list);
        TestSupport::clickSetting(panel, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->property("checked").toBool() && list->property("checked").toBool());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        TestSupport::clickSetting(panel, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->property("checked").toBool());
        QVERIFY(!option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.list")));

        TestSupport::clickSetting(panel, back);
        auto *importLevel = control("automationImportControlLevelButton");
        TestSupport::clickSetting(panel, importLevel);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(rename->property("checked").toBool());
        QVERIFY(option->customPermissionEnabled(QStringLiteral("tracks.rename")));
        TestSupport::clickSetting(panel, open);
        TestSupport::clickSetting(panel, group);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!rename->property("checked").toBool() && !list->property("checked").toBool());
        TestSupport::clickSetting(panel, rename);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(group->property("checked").toBool());
        QVERIFY(!list->property("checked").toBool());
        TestSupport::clickSetting(panel, expand);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!control("automationCustomTool_tracks.rename"));
        TestSupport::clickSetting(panel, back);
        auto *level = control("automationControlLevel");
        TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::Custom)));
        QCOMPARE(option->controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(!importLevel->isEnabled());

        TestSupport::clickSetting(panel, control("automationStdioConfigurationCopyButton"));
        if (QTest::currentTestFailed())
            return;
        QJsonParseError error;
        const auto config =
            QJsonDocument::fromJson(QGuiApplication::clipboard()->text().toUtf8(), &error).object();
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(QFileInfo(config.value(QStringLiteral("command")).toString()).isAbsolute());
        const auto args = config.value(QStringLiteral("args")).toArray();
        QVERIFY(args.contains(QStringLiteral("--include-tool=id:tracks.rename")));
        QVERIFY(!args.contains(QStringLiteral("--include-tool=id:tracks.list")));
        const auto levelFlag = args.toVariantList().indexOf(QStringLiteral("--control-level"));
        QVERIFY(levelFlag >= 0 && levelFlag + 1 < args.size());
        QCOMPARE(args.at(levelFlag + 1).toString(), QStringLiteral("l0"));
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        AutomationOption loaded;
        loaded.load(saved.value(QStringLiteral("automation")).toObject());
        QCOMPARE(loaded.controlLevel, AutomationOption::ControlLevel::Custom);
        QVERIFY(loaded.customPermissionEnabled(QStringLiteral("tracks.rename")));
        QVERIFY(!loaded.customPermissionEnabled(QStringLiteral("tracks.list")));
    }
    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto control = [&](const QString &name) { return TestSupport::settingsItem(reopened.bodyItem(), name); };
    TestSupport::clickSetting(reopened, control(QStringLiteral("automationOpenToolsetButton")));
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(reopened, control(QStringLiteral("automationCustomToolGroupExpand_tracks")));
    auto *rename = control(QStringLiteral("automationCustomTool_tracks.rename"));
    auto *list = control(QStringLiteral("automationCustomTool_tracks.list"));
    auto *group = control(QStringLiteral("automationCustomToolGroupSwitch_tracks"));
    QVERIFY(rename && list && group);
    QVERIFY(rename->property("checked").toBool() && group->property("checked").toBool());
    QVERIFY(!list->property("checked").toBool());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::automationServerReconfigurationUpdatesAccessAndConnectionDetails() {
    using namespace Automation::AutomationRuntimeStatus;
    namespace Mcp = AutomationWire::Mcp;
    const auto original = *appOptions->automation();
    const auto oldState = qApp->property(StateProperty);
    const auto oldEndpoint = qApp->property(EndpointProperty);
    const auto oldError = qApp->property(ErrorProperty);
    const auto restore = qScopeGuard([&] {
        qApp->setProperty(StateProperty, oldState);
        qApp->setProperty(EndpointProperty, oldEndpoint);
        qApp->setProperty(ErrorProperty, oldError);
        *appOptions->automation() = original;
        appOptions->saveAndNotify(AppOptionsGlobal::Automation);
    });
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer occupiedPort;
    QVERIFY(occupiedPort.listen(QHostAddress::LocalHost, 0));
    const auto port = occupiedPort.serverPort();
    auto *options = appOptions->automation();
    options->mcpEnabled = false;
    options->rpcEnabled = false;
    options->controlPort = port;
    options->accessRoots = {directory.path()};
    options->controlLevel = AutomationOption::ControlLevel::L1;
    options->customPermissions.clear();
    SingleInstanceCoordinator coordinator(directory.path(), QUuid::createUuid().toString());
    Automation::EditorMcpController controller(*context->m_coreRuntime, *appOptions, coordinator,
                                               AppHostMode::Gui, {});
    const auto before = context->m_coreRuntime->documentVersion();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Automation);
    if (QTest::currentTestFailed())
        return;
    const auto control = [&](const QString &name) { return TestSupport::settingsItem(panel.bodyItem(), name); };
    auto *endpointCopy = control(QStringLiteral("automationStreamableHttpEndpointCopyButton"));
    auto *configCopy = control(QStringLiteral("automationStreamableHttpConfigurationCopyButton"));
    auto *jsonRpcCopy = control(QStringLiteral("automationJsonRpcEndpointCopyButton"));
    auto *descriptionCopy = control(QStringLiteral("automationOpenRpcUrlCopyButton"));
    QVERIFY(jsonRpcCopy && descriptionCopy);
    auto *enabled = control(QStringLiteral("automationMcpEnabled"));
    auto *rpcEnabled = control(QStringLiteral("automationRpcEnabled"));
    auto *portEditor = control(QStringLiteral("automationControlPortEdit"));
    QVERIFY(enabled && rpcEnabled && portEditor);
    const auto configuredEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/mcp").arg(options->controlPort);
    };
    const auto configuredNativeEndpoint = [&] {
        return QStringLiteral("http://127.0.0.1:%1/automation/v1").arg(options->controlPort);
    };
    const auto checkNativeCopies = [&] {
        TestSupport::clickSetting(panel, jsonRpcCopy);
        QCOMPARE(QGuiApplication::clipboard()->text(), configuredNativeEndpoint());
        TestSupport::clickSetting(panel, descriptionCopy);
        QCOMPARE(QGuiApplication::clipboard()->text(), configuredNativeEndpoint() + "/openrpc.json");
    };
    checkNativeCopies();
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);

    TestSupport::clickSetting(panel, enabled);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::Error);
    const auto error = controller.errorString();
    QVERIFY(!error.isEmpty());
    const auto visibleText = [&](const QString &text) {
        for (const auto &id : {QStringLiteral("automationRuntimeErrorValue"), QStringLiteral("automationRuntimeStateValue")}) {
            const auto *label = control(id);
            if (label && label->isVisible() && label->property("text").toString() == text) return true;
        }
        return false;
    };
    QTRY_VERIFY(visibleText(AutomationPage::tr("Error")));
    QTRY_VERIFY(visibleText(error));
    occupiedPort.close();
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(!visibleText(error));
    QCOMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QVERIFY(controller.nativeEndpoint().isEmpty());

    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    const auto checkRoutes = [&](const bool mcp, const bool rpc) {
        for (const bool native : {false, true}) {
            QNetworkRequest request{
                QUrl(native ? configuredNativeEndpoint() : configuredEndpoint())};
            request.setTransferTimeout(5000);
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/json"));
            request.setRawHeader("Accept", "application/json");
            const auto method = native ? QStringLiteral("application.get_status")
                                       : QString::fromLatin1(Mcp::ToolsListMethod);
            if (!native) {
                request.setRawHeader("Accept", "application/json, text/event-stream");
                request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
                request.setRawHeader("Mcp-Method", Mcp::ToolsListMethod);
            }
            const auto message = Mcp::makeRequest(method, {}, {}, 1);
            const QScopedPointer<QNetworkReply> reply(
                network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
            QTRY_VERIFY(reply->isFinished());
            QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                     (native ? rpc : mcp) ? 200 : 404);
        }
        QNetworkRequest description{QUrl(configuredNativeEndpoint() + "/openrpc.json")};
        description.setTransferTimeout(5000);
        description.setRawHeader("Accept", "application/json");
        const QScopedPointer<QNetworkReply> reply(network.get(description));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                 rpc ? 200 : 404);
    };
    checkRoutes(true, false);
    {
        TestSupport::FileWriteBlocker blocked(appOptions->configPath());
        QVERIFY(blocked.block());
        QSignalSpy published(appOptions, &AppOptions::optionsChanged);
        TestSupport::clickSetting(panel, rpcEnabled);
        QVERIFY(published.isEmpty());
        QVERIFY(!options->rpcEnabled);
        QVERIFY(options->mcpEnabled);
        QVERIFY(controller.nativeEndpoint().isEmpty());
        QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
        checkRoutes(true, false);
        QVERIFY(blocked.restore());
    }
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkRoutes(true, true);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QVERIFY(options->rpcEnabled && !options->mcpEnabled);
    checkNativeCopies();
    checkRoutes(false, true);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, true);
    if (QTest::currentTestFailed())
        return;

    const auto checkTrackAccess = [&](const bool allowed) {
        QNetworkRequest request{QUrl(configuredEndpoint())};
        request.setTransferTimeout(5000);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        request.setRawHeader("Accept", "application/json, text/event-stream");
        request.setRawHeader("MCP-Protocol-Version", Mcp::ProtocolVersion);
        request.setRawHeader("Mcp-Method", Mcp::ToolsCallMethod);
        request.setRawHeader("Mcp-Name", "tracks.list");
        const auto message = Mcp::makeRequest(
            QString::fromLatin1(Mcp::ToolsCallMethod),
            {
                {QStringLiteral("name"),      QStringLiteral("tracks.list")                },
                {QStringLiteral("arguments"),
                 QJsonObject{{QStringLiteral("document_id"), before.documentId.toString()}}}
        },
            {}, 1);
        const QScopedPointer<QNetworkReply> reply(
            network.post(request, QJsonDocument(message).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        const auto body = reply->readAll();
        const auto response = QJsonDocument::fromJson(body).object();
        QVERIFY2(response.contains(QStringLiteral("result")), body.constData());
        const auto result = response.value(QStringLiteral("result")).toObject();
        const bool succeeded = !result.value(QStringLiteral("isError")).toBool();
        QVERIFY2(succeeded == allowed, body.constData());
        if (allowed) {
            QVERIFY2(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("tracks"))
                         .isArray(),
                     body.constData());
        } else {
            QCOMPARE(result.value(QStringLiteral("structuredContent"))
                         .toObject()
                         .value(QStringLiteral("code"))
                         .toString(),
                     QStringLiteral("permission_denied"));
        }
        QNetworkRequest nativeRequest{QUrl(configuredNativeEndpoint())};
        nativeRequest.setHeader(QNetworkRequest::ContentTypeHeader,
                                QStringLiteral("application/json"));
        nativeRequest.setRawHeader("Accept", "application/json");
        const QJsonObject nativeMessage{
            {"jsonrpc", "2.0"                                                     },
            {"id",      1                                                         },
            {"method",  "tracks.list"                                             },
            {"params",  QJsonObject{{"document_id", before.documentId.toString()}}},
        };
        const QScopedPointer<QNetworkReply> nativeReply(network.post(
            nativeRequest, QJsonDocument(nativeMessage).toJson(QJsonDocument::Compact)));
        QTRY_VERIFY(nativeReply->isFinished());
        QCOMPARE(nativeReply->error(), QNetworkReply::NoError);
        const auto nativeResponse = QJsonDocument::fromJson(nativeReply->readAll()).object();
        QCOMPARE(nativeResponse.contains("result"), allowed);
        if (!allowed)
            QCOMPARE(nativeResponse.value("error")
                         .toObject()
                         .value("data")
                         .toObject()
                         .value("code")
                         .toString(),
                     QStringLiteral("permission_denied"));
    };
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;

    auto *level = control(QStringLiteral("automationControlLevel"));
    QVERIFY(level);
    TestSupport::chooseSetting(panel, level, TestSupport::settingIndex(level, int(AutomationOption::ControlLevel::Custom)));
    checkTrackAccess(false);
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(panel, control(QStringLiteral("automationOpenToolsetButton")));
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomToolGroupExpand_tracks")));
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCustomTool_tracks.list")));
    if (QTest::currentTestFailed())
        return;
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickSetting(panel, control(QStringLiteral("automationCloseToolsetButton")));

    QTcpServer nextPort;
    QVERIFY(nextPort.listen(QHostAddress::LocalHost, 0));
    const auto newPort = nextPort.serverPort();
    nextPort.close();
    TestSupport::enterSettingText(panel, portEditor, QString::number(newPort));
    QTRY_COMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    QTRY_COMPARE(qApp->property(EndpointProperty).toString(), configuredEndpoint());
    QCOMPARE(options->controlPort, newPort);
    QCOMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    checkNativeCopies();
    checkTrackAccess(true);
    if (QTest::currentTestFailed())
        return;
    QTcpServer releasedPort;
    QVERIFY(releasedPort.listen(QHostAddress::LocalHost, port));

    TestSupport::clickSetting(panel, configCopy);
    if (QTest::currentTestFailed())
        return;
    QJsonParseError parseError;
    const auto config =
        QJsonDocument::fromJson(QGuiApplication::clipboard()->text().toUtf8(), &parseError).object();
    QCOMPARE(parseError.error, QJsonParseError::NoError);
    QCOMPARE(config.value(QStringLiteral("url")).toString(), configuredEndpoint());
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerReady);
    checkRoutes(true, false);
    TestSupport::clickSetting(panel, enabled);
    QTRY_COMPARE(coordinator.automationState().state,
                 SingleInstanceAutomationState::ServerDisabled);
    QVERIFY(qApp->property(EndpointProperty).toString().isEmpty());
    QVERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QTcpServer stoppedPort;
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));
    stoppedPort.close();
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_COMPARE(controller.nativeEndpoint(), configuredNativeEndpoint());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server ready")));
    QCOMPARE(coordinator.automationState().state, SingleInstanceAutomationState::ServerDisabled);
    checkRoutes(false, true);
    TestSupport::clickSetting(panel, rpcEnabled);
    QTRY_VERIFY(controller.nativeEndpoint().isEmpty());
    QTRY_VERIFY(visibleText(AutomationPage::tr("Server disabled")));
    QVERIFY(stoppedPort.listen(QHostAddress::LocalHost, newPort));

    TestSupport::clickSetting(panel, control(QStringLiteral("automationRandomizePort")));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(options->controlPort != newPort);
    checkNativeCopies();
    TestSupport::clickSetting(panel, endpointCopy);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QGuiApplication::clipboard()->text(), configuredEndpoint());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
