pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Options
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

OptionsForm {
    id: form
    readonly property string folderButton: qsTranslate("DeveloperPage", "Open Folder...")
    sections: [
        {title: qsTranslate("DeveloperPage", "App Data"), rows: [
            {name: "developerConfig", key: Setting.Config, kind: OptionsForm.Action, label: qsTranslate("DeveloperPage", "Config File"), text: folderButton},
            {name: "developerLogs", key: Setting.Logs, kind: OptionsForm.Action, label: qsTranslate("DeveloperPage", "Log Folder"), text: folderButton},
            {name: "developerDumps", key: Setting.Dumps, kind: OptionsForm.Action, label: qsTranslate("DeveloperPage", "Dump Folder"), text: folderButton}
        ]},
        {title: qsTranslate("DeveloperPage", "Diagnostics"), rows: [
            {name: "developerDiagnostics", key: Setting.EnableDiagnostics, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Enable diagnostic output"),
             help: qsTranslate("DeveloperPage", "Print event loop performance statistics to debug output")},
            {name: "developerLogWindow", key: Setting.ShowLogWindow, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Show log window"),
             help: qsTranslate("DeveloperPage", "Open a standalone window that shows application logs with level, tag and text filters")},
            {name: "developerTimelineOverlay", key: Setting.ShowTimelineDebugInfo, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Show timeline debug overlay"),
             help: qsTranslate("DeveloperPage", "Display piece boundaries and range overlays on the timeline")},
            {name: "developerClipInfo", key: Setting.ShowClipDebugInfo, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Show clip debug info"),
             help: qsTranslate("DeveloperPage", "Display clip ID and detailed time info on track clips")},
            {name: "developerLogTouch", key: Setting.LogTouchEvents, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Log touch events"),
             help: qsTranslate("DeveloperPage", "Record every touch event the editor receives, with point states and gesture phase. Filter the log window by the EditorTouchController tag")}
        ]},
        {title: qsTranslate("DeveloperPage", "Document Recovery"), rows: [
            {name: "developerRecoveryRetention", key: Setting.AutoRecoveryRetentionDays, kind: OptionsForm.Choice, label: qsTranslate("DeveloperPage", "Keep unhandled backups"),
             help: qsTranslate("DeveloperPage", "Backups of documents that were not closed normally are kept this long. Entries you handle in the recovery dialog are deleted immediately.")},
            {name: "developerRecoveryFolder", key: Setting.RecoveryFolder, kind: OptionsForm.Action, label: qsTranslate("DeveloperPage", "Backup Folder"), text: folderButton}
        ]},
        {title: qsTranslate("DeveloperPage", "Experimental"), rows: [
            {name: "developerDetachPanels", key: Setting.EnablePanelDetach, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Enable panel detach"),
             help: qsTranslate("DeveloperPage", "Show the detach button on panel title bars to separate panels into standalone windows")},
            {name: "developerHideMainMenuInWindow", key: Setting.HideMainMenuInWindow, kind: OptionsForm.Toggle, label: qsTranslate("DeveloperPage", "Hide the main menu bar in the window"),
             help: qsTranslate("DeveloperPage", "Drop the menu bar section from the title bar to preview the macOS chrome, where the menu lives in the system menu bar")}
        ]},
        {title: qsTranslate("DeveloperPage", "Inference Engine State"), rows: [
            {name: "developerEngineState", label: qsTranslate("DeveloperPage", "Inference Engine State"), fullWidth: true, component: engineState}
        ]}
    ]
    Component {
        id: engineState
        Ui.ControlSurface {
            id: treeFrame
            fill: Theme.surfaceInput
            stroke: Theme.controlBorderDefault
            implicitHeight: 456
            Basic.HorizontalHeaderView {
                id: header
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 1
                anchors.rightMargin: 1 + verticalBar.gutter
                height: UiMetrics.controlHeight
                syncView: tree
                clip: true
                delegate: Rectangle {
                    id: cell
                    required property var display
                    color: Theme.controlFillDefault
                    implicitWidth: label.implicitWidth + 12
                    implicitHeight: UiMetrics.controlHeight
                    Text {
                        id: label
                        anchors.fill: parent
                        leftPadding: 6
                        verticalAlignment: Text.AlignVCenter
                        text: cell.display || ""
                        color: Theme.textPrimary
                        font: form.panel.controlFont
                    }
                }
            }
            TreeView {
                id: tree
                DialogFocus.tabStop: true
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
                selectionMode: TableView.SingleSelection
                selectionModel: ItemSelectionModel {
                    model: tree.model
                    onCurrentChanged: current => {
                        if (current.valid)
                            select(current, ItemSelectionModel.ClearAndSelect | ItemSelectionModel.Rows)
                    }
                }
                TapHandler {
                    onTapped: point => {
                        const pos = tree.contentItem.mapFromItem(null, point.scenePosition)
                        if (tree.cellAtPosition(pos).y < 0)
                            tree.selectionModel.clear()
                    }
                }
                model: form.controller.engineState
                editTriggers: TableView.NoEditTriggers
                columnWidthProvider: column => column === 0 ? form.controller.keyColumnWidth : Math.max(60, tree.width - form.controller.keyColumnWidth)
                delegate: Basic.TreeViewDelegate {
                    id: entry
                    text: entry.model.display || ""
                    indentation: 10
                    spacing: 2
                    implicitHeight: Math.max(22, label.implicitHeight + 4)
                    font: form.panel.controlFont
                    indicator: Ui.EditorIcon {
                        readonly property real inset: entry.leftMargin + entry.depth * entry.indentation
                        x: entry.mirrored ? entry.width - inset - width : inset
                        height: entry.height
                        glyph: !entry.isTreeNode || !entry.hasChildren ? ""
                             : entry.expanded ? "chevron_down_16_regular"
                             : entry.mirrored ? "chevron_left_16_regular" : "chevron_right_16_regular"
                        tint: label.color
                    }
                    background: Rectangle {
                        color: entry.highlighted ? Theme.selectionFill : "transparent"
                    }
                    contentItem: Text {
                        id: label
                        text: entry.text
                        font: entry.font
                        color: entry.highlighted ? Theme.textAccent : Theme.textPrimary
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }
                Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                    id: verticalBar
                    viewport: tree
                    headerItem: header
                    needed: tree.contentHeight > treeFrame.height - tree.y - 1
                            - (form.controller.keyColumnWidth + 60 > treeFrame.width - 2 ? horizontalBar.extent : 0)
                }
                Basic.ScrollBar.horizontal: Ui.ScrollAreaBar {
                    id: horizontalBar
                    viewport: tree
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
