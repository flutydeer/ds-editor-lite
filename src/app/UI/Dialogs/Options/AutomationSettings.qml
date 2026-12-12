pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

FocusScope {
    id: automation
    required property QtObject panel
    required property QtObject controller
    property point screenOrigin
    property bool namedTools: false
    property bool visited: false
    property real slide: namedTools ? 1 : 0
    clip: true
    Behavior on slide {
        enabled: automation.panel.animationScale > 0
        NumberAnimation { duration: Math.round(300 * automation.panel.animationScale); easing.type: Easing.OutCubic }
    }
    function openTools() {
        visited = true
        namedTools = true
        if (tools.item) tools.item.scrollToTop()
    }
    function back() {
        namedTools = false
        access.scrollToTop()
    }
    function dismissTransient(): bool {
        if (!namedTools) return access.dismissTransient()
        back()
        return true
    }
    function revealControl(item: Item) {
        if (namedTools && tools.item) tools.item.revealControl(item)
        else access.revealControl(item)
    }
    OptionsForm {
        id: access
        x: -Math.round(automation.width * 0.28 * automation.slide)
        width: automation.width
        height: automation.height
        visible: automation.slide < 1
        enabled: !automation.namedTools && automation.slide === 0
        panel: automation.panel
        controller: automation.controller
        screenOrigin: Qt.point(automation.screenOrigin.x + x, automation.screenOrigin.y)
        sections: [
            {title: qsTranslate("AutomationPage", "Local Server"), rows: [
                {name: "automationMcpEnabled", key: Setting.Mcp, kind: OptionsForm.Toggle, label: qsTranslate("AutomationPage", "Enable MCP Server"),
                 help: () => access.settingValues.get(Setting.McpHelp), enableWhen: () => access.settingValues.get(Setting.McpEditable)},
                {name: "automationRpcEnabled", key: Setting.Rpc, kind: OptionsForm.Toggle, label: qsTranslate("AutomationPage", "Enable JSON-RPC Server"),
                 help: () => access.settingValues.get(Setting.RpcHelp), enableWhen: () => access.settingValues.get(Setting.RpcEditable)},
                {name: "automationPortRow", key: Setting.Port, label: qsTranslate("AutomationPage", "Control Port"),
                 component: port, help: () => access.settingValues.get(Setting.PortHelp), enableWhen: () => access.settingValues.get(Setting.PortEditable)},
                {name: "automationRuntimeState", key: Setting.State, label: qsTranslate("AutomationPage", "Runtime Status"), component: state},
                {name: "automationLastError", key: Setting.LastError, label: qsTranslate("AutomationPage", "Last Error"),
                 component: lastError, showWhen: () => access.settingValues.get(Setting.LastError) !== ""}
            ]},
            {title: qsTranslate("AutomationPage", "Connection Configurations"), rows: [
                {name: "automationStdioConfigurationCopyButton", key: Setting.Stdio, kind: OptionsForm.Action, label: qsTranslate("AutomationPage", "STDIO Connector"),
                 help: () => access.controller.connectionDescription(), text: qsTranslate("AutomationPage", "Copy Configuration")},
                {name: "automationHTTP", label: qsTranslate("AutomationPage", "Streamable HTTP"), component: http,
                 help: qsTranslate("AutomationPage", "Connects directly to the editor's configured MCP endpoint")},
                {name: "automationJSONRPC", label: qsTranslate("AutomationPage", "JSON-RPC"), component: rpc,
                 help: qsTranslate("AutomationPage", "Call automation methods directly, with an OpenRPC API description")}
            ]},
            {title: qsTranslate("AutomationPage", "Access Control"), rows: [
                {name: "automationControlLevel", key: Setting.Level, kind: OptionsForm.Choice, label: qsTranslate("AutomationPage", "Control Level"),
                 help: () => access.settingValues.get(Setting.LevelHelp), enableWhen: () => access.settingValues.get(Setting.LevelEditable)},
                {name: "automationCustomToolset", label: qsTranslate("AutomationPage", "Custom Toolset"), component: toolset,
                 help: () => access.settingValues.get(Setting.Summary)},
                {name: "automationAccessRoots", key: Setting.Roots, kind: OptionsForm.Paths, label: qsTranslate("AutomationPage", "File Access Permissions"),
                 help: () => access.settingValues.get(Setting.RootsHelp), topAligned: true}
            ]}
        ]
    }
    Rectangle {
        anchors.fill: access
        visible: access.visible && opacity > 0
        color: "black"
        opacity: 0.35 * automation.slide
    }
    Loader {
        id: tools
        x: Math.round(automation.width * (1 - automation.slide))
        width: automation.width
        height: automation.height
        active: automation.visited
        visible: automation.slide > 0
        enabled: automation.namedTools && automation.slide === 1
        sourceComponent: AutomationToolset {
            panel: automation.panel
            controller: automation.controller
            screenOrigin: Qt.point(automation.screenOrigin.x + tools.x, automation.screenOrigin.y)
            onBackRequested: automation.back()
        }
    }
    component CopyAction: SettingsButton {
        required property int operation
        form: access
        outlined: false
        onClicked: automation.controller.trigger(operation)
    }
    component StatusValue: TextEdit {
        id: value
        readOnly: true
        selectByMouse: true
        Controls.TextEditContext { editor: value }
        color: Theme.textSecondary
        font: access.labelFont(12)
        renderType: Text.NativeRendering
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignRight
        height: 28
        Accessible.role: Accessible.StaticText
    }
    Component {
        id: state
        StatusValue { objectName: "automationRuntimeStateValue"; text: access.settingValues.get(Setting.State) }
    }
    Component {
        id: lastError
        StatusValue { objectName: "automationRuntimeErrorValue"; text: access.settingValues.get(Setting.LastError) }
    }
    Component {
        id: port
        Row {
            spacing: 6
            CopyAction { objectName: "automationRandomizePort"; operation: Setting.Randomize; text: qsTranslate("AutomationPage", "Randomize") }
            SettingsRange {
                form: access
                setting: ({name: "automationControlPort", key: Setting.Port, label: qsTranslate("AutomationPage", "Control Port"), min: 1, max: 65535, step: 1, spinOnly: true})
            }
        }
    }
    Component {
        id: http
        Row {
            spacing: 6
            CopyAction { objectName: "automationStreamableHttpEndpointCopyButton"; operation: Setting.HttpEndpoint; text: qsTranslate("AutomationPage", "Copy Endpoint") }
            CopyAction { objectName: "automationStreamableHttpConfigurationCopyButton"; operation: Setting.HttpConfig; text: qsTranslate("AutomationPage", "Copy Configuration") }
        }
    }
    Component {
        id: rpc
        Row {
            spacing: 6
            CopyAction { objectName: "automationJsonRpcEndpointCopyButton"; operation: Setting.RpcEndpoint; text: qsTranslate("AutomationPage", "Copy Endpoint") }
            CopyAction { objectName: "automationOpenRpcUrlCopyButton"; operation: Setting.Description; text: qsTranslate("AutomationPage", "Copy API Description URL") }
        }
    }
    Component {
        id: toolset
        Row {
            spacing: 6
            CopyAction {
                objectName: "automationImportControlLevelButton"
                text: qsTranslate("AutomationPage", "Import Control Level")
                operation: Setting.Import
                enabled: access.settingValues.get(Setting.CanImport)
            }
            SettingsIconButton {
                objectName: "automationOpenToolsetButton"
                form: access
                glyph: "chevron_right_16_regular"
                label: qsTranslate("AutomationPage", "Open toolset")
                onClicked: automation.openTools()
            }
        }
    }
}
