pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

OptionsForm {
    id: form
    readonly property string folderButton: qsTranslate("DeveloperPage", "Open Folder...")
    sections: [
        {title: qsTranslate("DeveloperPage", "App Data"), rows: [
            {name: "developerConfig", key: "config", kind: "action", label: qsTranslate("DeveloperPage", "Config File"), text: folderButton},
            {name: "developerLogs", key: "logs", kind: "action", label: qsTranslate("DeveloperPage", "Log Folder"), text: folderButton},
            {name: "developerDumps", key: "dumps", kind: "action", label: qsTranslate("DeveloperPage", "Dump Folder"), text: folderButton}
        ]},
        {title: qsTranslate("DeveloperPage", "Diagnostics"), rows: [
            {name: "developerDiagnostics", key: "enableDiagnostics", kind: "toggle", label: qsTranslate("DeveloperPage", "Enable diagnostic output"),
             help: qsTranslate("DeveloperPage", "Print event loop performance statistics to debug output")},
            {name: "developerLogWindow", key: "showLogWindow", kind: "toggle", label: qsTranslate("DeveloperPage", "Show log window"),
             help: qsTranslate("DeveloperPage", "Open a standalone window that shows application logs with level, tag and text filters")},
            {name: "developerTimelineOverlay", key: "showTimelineDebugInfo", kind: "toggle", label: qsTranslate("DeveloperPage", "Show timeline debug overlay"),
             help: qsTranslate("DeveloperPage", "Display piece boundaries and range overlays on the timeline")},
            {name: "developerClipInfo", key: "showClipDebugInfo", kind: "toggle", label: qsTranslate("DeveloperPage", "Show clip debug info"),
             help: qsTranslate("DeveloperPage", "Display clip ID and detailed time info on track clips")},
            {name: "developerLogTouch", key: "logTouchEvents", kind: "toggle", label: qsTranslate("DeveloperPage", "Log touch events"),
             help: qsTranslate("DeveloperPage", "Record every touch event the editor receives, with point states and gesture phase. Filter the log window by the EditorTouchController tag")}
        ]},
        {title: qsTranslate("DeveloperPage", "Document Recovery"), rows: [
            {name: "developerRecoveryRetention", key: "autoRecoveryRetentionDays", kind: "choice", label: qsTranslate("DeveloperPage", "Keep unhandled backups"),
             help: qsTranslate("DeveloperPage", "Backups of documents that were not closed normally are kept this long. Entries you handle in the recovery dialog are deleted immediately.")},
            {name: "developerRecoveryFolder", key: "recoveryFolder", kind: "action", label: qsTranslate("DeveloperPage", "Backup Folder"), text: folderButton}
        ]},
        {title: qsTranslate("DeveloperPage", "Experimental"), rows: [
            {name: "developerDetachPanels", key: "enablePanelDetach", kind: "toggle", label: qsTranslate("DeveloperPage", "Enable panel detach"),
             help: qsTranslate("DeveloperPage", "Show the detach button on panel title bars to separate panels into standalone windows")},
            {name: "developerHideMainMenuInWindow", key: "hideMainMenuInWindow", kind: "toggle", label: qsTranslate("DeveloperPage", "Hide the main menu bar in the window"),
             help: qsTranslate("DeveloperPage", "Drop the menu bar section from the title bar to preview the macOS chrome, where the menu lives in the system menu bar")}
        ]},
        {title: qsTranslate("DeveloperPage", "Inference Engine State"), rows: [
            {name: "developerEngineState", label: qsTranslate("DeveloperPage", "Inference Engine State"), fullWidth: true, component: engineState}
        ]}
    ]
    Component {
        id: engineState
        Rectangle {
            id: treeFrame
            color: form.colors["surface.input"]
            border.color: form.colors["control.border.default"]
            radius: 4
            implicitHeight: 456
            Basic.HorizontalHeaderView {
                id: header
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 1
                anchors.rightMargin: 1 + verticalBar.gutter
                height: 28
                syncView: tree
                clip: true
                delegate: Rectangle {
                    id: cell
                    required property var display
                    color: form.colors["control.fill.default"]
                    implicitWidth: label.implicitWidth + 12
                    implicitHeight: 28
                    Text {
                        id: label
                        anchors.fill: parent
                        leftPadding: 6
                        verticalAlignment: Text.AlignVCenter
                        text: cell.display || ""
                        color: form.colors["text.primary"]
                        font: form.panel.controlFont
                        renderType: Text.NativeRendering
                    }
                }
            }
            TreeView {
                id: tree
                readonly property bool settingsTabStop: true
                objectName: "developerEngineState"
                anchors.top: header.bottom
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 1
                anchors.rightMargin: 1 + verticalBar.gutter
                anchors.bottomMargin: 1 + horizontalBar.gutter
                clip: true
                activeFocusOnTab: true
                keyNavigationEnabled: true
                selectionBehavior: TableView.SelectRows
                selectionModel: ItemSelectionModel { model: tree.model }
                model: form.controller.engineState
                editTriggers: TableView.NoEditTriggers
                columnWidthProvider: column => column === 0 ? form.controller.keyColumnWidth : Math.max(60, tree.width - form.controller.keyColumnWidth)
                delegate: Basic.TreeViewDelegate {
                    id: entry
                    text: entry.model.display || ""
                    indentation: 10
                    implicitHeight: Math.max(22, label.implicitHeight + 4)
                    font: form.panel.controlFont
                    background: Rectangle {
                        color: entry.selected ? form.colors["selection.fill"] : "transparent"
                    }
                    contentItem: Text {
                        id: label
                        text: entry.text
                        font: entry.font
                        color: form.colors[entry.selected ? "text.accent" : "text.primary"]
                        renderType: Text.NativeRendering
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }
                Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                    id: verticalBar
                    viewport: tree
                    colors: form.colors
                    headerItem: header
                    needed: tree.contentHeight > treeFrame.height - tree.y - 1
                            - (form.controller.keyColumnWidth + 60 > treeFrame.width - 2 ? horizontalBar.extent : 0)
                }
                Basic.ScrollBar.horizontal: Ui.ScrollAreaBar {
                    id: horizontalBar
                    viewport: tree
                    colors: form.colors
                    needed: form.controller.keyColumnWidth + 60 > tree.width
                }
                Component.onCompleted: expandRecursively()
                Connections {
                    target: tree.model
                    function onModelReset() { Qt.callLater(() => tree.expandRecursively()) }
                }
            }
        }
    }
}
