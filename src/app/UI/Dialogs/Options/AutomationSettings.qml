pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Options
import DsEditor.Theme
import "qrc:/ui" as Controls

FocusScope {
    id: automation
    required property QtObject panel
    required property QtObject controller
    readonly property OptionsCatalog catalog: OptionsCatalog {}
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
    function revealRow(name) {
        if (namedTools)
            back()
        return access.revealRow(name)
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
        sections: automation.catalog.bind(6, [
            {rows: {
                automationRuntimeState: {key: Setting.State, component: state},
                automationLastError: {key: Setting.LastError, component: lastError,
                    showWhen: () => access.settingValues.get(Setting.LastError) !== ""},
                automationMcpEnabled: {key: Setting.Mcp, kind: OptionsForm.Toggle,
                    help: () => access.settingValues.get(Setting.McpHelp)
                        || automation.catalog.row("automationMcpEnabled").help,
                    enableWhen: () => access.settingValues.get(Setting.McpEditable)},
                automationRpcEnabled: {key: Setting.Rpc, kind: OptionsForm.Toggle,
                    help: () => access.settingValues.get(Setting.RpcHelp)
                        || automation.catalog.row("automationRpcEnabled").help,
                    enableWhen: () => access.settingValues.get(Setting.RpcEditable)},
                automationPortRow: {key: Setting.Port, component: port,
                    help: () => access.settingValues.get(Setting.PortHelp)
                        || automation.catalog.row("automationPortRow").help,
                    enableWhen: () => access.settingValues.get(Setting.PortEditable)}
            }},
            {rows: {
                automationStdioConfigurationCopyButton: {key: Setting.Stdio, kind: OptionsForm.Action,
                    help: () => access.controller.connectionDescription(),
                    text: qsTranslate("AutomationPage", "Copy Configuration")},
                automationHTTP: {component: http,
                    help: automation.catalog.row("automationHTTP").help},
                automationJSONRPC: {component: rpc,
                    help: automation.catalog.row("automationJSONRPC").help}
            }},
            {rows: {
                automationControlLevel: {key: Setting.Level, kind: OptionsForm.Choice,
                    help: () => access.settingValues.get(Setting.LevelHelp),
                    enableWhen: () => access.settingValues.get(Setting.LevelEditable)},
                automationCustomToolset: {component: toolset,
                    help: () => access.settingValues.get(Setting.Summary)},
                automationAccessRoots: {key: Setting.Roots, kind: OptionsForm.Paths,
                    help: () => access.settingValues.get(Setting.RootsHelp), block: true}
            }}
        ])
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
            color: access.visible ? Theme.surfaceWindow : "transparent"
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
        font: access.labelFont(UiMetrics.captionPixels)
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignRight
        height: UiMetrics.controlHeight
        Accessible.role: Accessible.StaticText
    }
    component StatusDot: Item {
        property color color: "transparent"
        width: 6
        height: UiMetrics.controlHeight
        Rectangle {
            anchors.centerIn: parent
            width: 6
            height: 6
            radius: 3
            color: parent.color
        }
    }
    Component {
        id: state
        Row {
            spacing: 6
            StatusDot {
                visible: access.settingValues.get(Setting.StateTone) === 1
                color: Theme.statusSuccess
            }
            StatusValue {
                objectName: "automationRuntimeStateValue"
                text: access.settingValues.get(Setting.State)
                color: access.settingValues.get(Setting.StateTone) === 2 ? Theme.statusError : Theme.textSecondary
            }
        }
    }
    Component {
        id: lastError
        Row {
            spacing: 6
            StatusDot { color: Theme.statusError }
            StatusValue {
                objectName: "automationRuntimeErrorValue"
                text: access.settingValues.get(Setting.LastError)
                color: Theme.statusError
            }
        }
    }
    Component {
        id: port
        Row {
            spacing: UiMetrics.controlSpacing
            CopyAction { objectName: "automationRandomizePort"; operation: Setting.Randomize; text: qsTranslate("AutomationPage", "Randomize") }
            SettingsRange {
                form: access
                setting: ({name: "automationControlPort", key: Setting.Port, label: automation.catalog.row("automationPortRow").label, min: 1, max: 65535, step: 1, spinOnly: true})
            }
        }
    }
    Component {
        id: http
        Row {
            spacing: UiMetrics.controlSpacing
            CopyAction { objectName: "automationStreamableHttpEndpointCopyButton"; operation: Setting.HttpEndpoint; text: qsTranslate("AutomationPage", "Copy Endpoint") }
            CopyAction { objectName: "automationStreamableHttpConfigurationCopyButton"; operation: Setting.HttpConfig; text: qsTranslate("AutomationPage", "Copy Configuration") }
        }
    }
    Component {
        id: rpc
        Row {
            spacing: UiMetrics.controlSpacing
            CopyAction { objectName: "automationJsonRpcEndpointCopyButton"; operation: Setting.RpcEndpoint; text: qsTranslate("AutomationPage", "Copy Endpoint") }
            CopyAction { objectName: "automationOpenRpcUrlCopyButton"; operation: Setting.Description; text: qsTranslate("AutomationPage", "Copy API Description URL") }
        }
    }
    Component {
        id: toolset
        Row {
            spacing: UiMetrics.controlSpacing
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
