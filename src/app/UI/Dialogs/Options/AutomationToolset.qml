pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Options
import "qrc:/ui" as Controls

Rectangle {
    id: tools
    required property QtObject panel
    required property QtObject controller
    required property point screenOrigin
    readonly property var settingValues: controller.values
    property string errorText: ""
    signal backRequested()
    color: Theme.surfaceWindow
    function scrollToTop() {
        scrollBars.stopWheelMotion()
        toolList.contentY = 0
    }
    function revealControl(control) {
        if (control === back)
            return
        scrollBars.stopWheelMotion()
        const y = control.mapToItem(toolList.contentItem, 0, 0).y
        if (y < toolList.contentY + 6)
            toolList.contentY = Math.max(0, y - 6)
        else if (y + control.height > toolList.contentY + toolList.height - 6)
            toolList.contentY = Math.min(Math.max(0, toolList.contentHeight - toolList.height),
                                         y + control.height - toolList.height + 6)
    }
    Connections {
        target: controller
        function onWriteFailed(title, message, modal) { tools.errorText = message }
    }
    Row {
        id: header
        x: 16; y: 16
        width: parent.width - 32
        spacing: 6
        SettingsIconButton {
            id: back
            objectName: "automationCloseToolsetButton"
            form: tools
            glyph: "chevron_left_16_regular"
            label: qsTranslate("AutomationPage", "Back to Access Control")
            onClicked: tools.backRequested()
        }
        Controls.ScreenLabel {
            objectName: "automationToolsetPageTitle"
            width: parent.width - back.width - parent.spacing; height: back.height
            text: qsTranslate("AutomationPage", "Custom Toolset")
            font: Qt.font({family: tools.panel.controlFont.family, pixelSize: 15})
            color: Theme.textSecondary; backgroundColor: tools.color
            originRoot: tools; rootOrigin: tools.screenOrigin
        }
    }
    Flickable {
        id: toolList
        objectName: "automationToolsetListScroll"
        anchors.top: header.bottom; anchors.topMargin: 6
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        clip: true
        contentWidth: width
        contentHeight: cards.implicitHeight + 16
        boundsBehavior: Flickable.StopAtBounds
        onMovementStarted: scrollBars.stopWheelMotion()
        onVisibleChanged: if (!visible) scrollBars.stopWheelMotion()
        Column {
            id: cards
            x: 16; width: toolList.width - 32; spacing: 6
            Basic.Label {
                visible: tools.errorText.length > 0
                text: tools.errorText
                color: Theme.statusError
                Accessible.role: Accessible.AlertMessage
            }
            Basic.Label {
                visible: tools.controller.groups.length === 0
                text: qsTranslate("AutomationPage", "No public tools available") + "\n" + qsTranslate("AutomationPage", "Public tools appear here when the automation manifest is ready")
                color: Theme.textPrimary
            }
            Repeater {
                model: tools.controller.groups
                delegate: Item {
                    id: group
                    required property var modelData
                    property bool expanded: false
                    objectName: "automationCustomToolGroup_" + modelData.id
                    width: cards.width
                    implicitHeight: groupItems.implicitHeight + 10
                    Controls.ScreenControlShape {
                        anchors.fill: parent
                        fill: Theme.surfacePanel; radius: 8
                        originRoot: tools; rootOrigin: tools.screenOrigin
                    }
                    Column {
                        id: groupItems
                        x: 10; y: 5; width: parent.width - 20
                        Item {
                            width: parent.width; height: 34
                            Controls.ScreenLabel {
                                width: Math.max(0, expand.x - 6); height: parent.height
                                text: tools.settingValues.get(Setting.GroupTitles)[group.modelData.id]
                                font: Qt.font({family: tools.panel.controlFont.family, pixelSize: 13})
                                color: Theme.textPrimary; backgroundColor: Theme.surfacePanel
                                originRoot: tools; rootOrigin: tools.screenOrigin
                            }
                            SettingsIconButton {
                                id: expand
                                anchors.right: groupSwitch.left; anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                objectName: "automationCustomToolGroupExpand_" + group.modelData.id
                                form: tools
                                glyph: group.expanded ? "chevron_down_16_regular" : "chevron_right_16_regular"
                                label: group.expanded ? qsTranslate("AutomationPage", "Collapse tool group") : qsTranslate("AutomationPage", "Expand tool group")
                                onClicked: {
                                    group.expanded = !group.expanded
                                    // Finish both layouts before another click reaches a neighboring group.
                                    groupItems.forceLayout()
                                    cards.forceLayout()
                                }
                            }
                            SettingsSwitch {
                                id: groupSwitch
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                form: tools
                                saved: tools.settingValues.get(Setting.GroupStates)[group.modelData.id]
                                onChangeRequested: value => tools.controller.setGroupEnabled(group.modelData.id, value)
                                setting: ({name: "automationCustomToolGroupSwitch_" + group.modelData.id,
                                           label: tools.settingValues.get(Setting.GroupTitles)[group.modelData.id],
                                           help: qsTranslate("AutomationPage", "Enable or disable all tools in this group")})
                                enabled: group.modelData.editable > 0
                            }
                        }
                        Repeater {
                            model: group.expanded ? group.modelData.tools : []
                            delegate: Item {
                                id: operation
                                required property var modelData
                                width: groupItems.width; height: 42
                                SettingsStroke { width: parent.width; height: 8; form: tools; kind: SettingsControlStroke.Divider; inactive: Theme.borderSubtle }
                                Controls.ScreenLabel {
                                    y: 8; width: Math.max(0, permission.x - 6); height: parent.height - y
                                    text: operation.modelData.id
                                    font: Qt.font({family: tools.panel.controlFont.family, pixelSize: 13})
                                    color: Theme.textPrimary; backgroundColor: Theme.surfacePanel
                                    originRoot: tools; rootOrigin: tools.screenOrigin
                                }
                                SettingsSwitch {
                                    id: permission
                                    anchors.right: parent.right
                                    y: 8 + (parent.height - 8 - height) / 2
                                    form: tools
                                    saved: tools.settingValues.get(Setting.ToolStates)[operation.modelData.id]
                                    onChangeRequested: value => tools.controller.setToolEnabled(operation.modelData.id, value)
                                    setting: ({name: "automationCustomTool_" + operation.modelData.id,
                                               label: operation.modelData.id})
                                    enabled: !operation.modelData.intrinsic
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    OptionPageScrollBars {
        id: scrollBars
        anchors.fill: toolList
        viewport: toolList
        contentHeight: toolList.contentHeight
        contentY: toolList.contentY
        onScrollRequested: offset => toolList.contentY = offset
    }
}
