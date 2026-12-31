pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Options
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

OptionsForm {
    id: form
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    readonly property string folderButton: qsTranslate("DeveloperPage", "Open Folder...")
    sections: catalog.bind(7, [
        {rows: {
            developerConfig: {key: Setting.Config, kind: OptionsForm.Action, text: folderButton},
            developerLogs: {key: Setting.Logs, kind: OptionsForm.Action, text: folderButton},
            developerDumps: {key: Setting.Dumps, kind: OptionsForm.Action, text: folderButton}
        }},
        {rows: {
            developerDiagnostics: {key: Setting.EnableDiagnostics, kind: OptionsForm.Toggle},
            developerLogWindow: {key: Setting.ShowLogWindow, kind: OptionsForm.Toggle},
            developerTimelineOverlay: {key: Setting.ShowTimelineDebugInfo, kind: OptionsForm.Toggle},
            developerClipInfo: {key: Setting.ShowClipDebugInfo, kind: OptionsForm.Toggle},
            developerLogTouch: {key: Setting.LogTouchEvents, kind: OptionsForm.Toggle}
        }},
        {rows: {
            developerDetachPanels: {key: Setting.EnablePanelDetach, kind: OptionsForm.Toggle},
            developerHideMainMenuInWindow: {key: Setting.HideMainMenuInWindow, kind: OptionsForm.Toggle}
        }},
        {rows: {
            developerEngineState: {fullWidth: true, component: engineState}
        }}
    ])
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
                Ui.ScrollGesture { viewport: tree }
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
                    color: entry.highlighted ? Theme.listSelectionFill : "transparent"
                    }
                    contentItem: Text {
                        id: label
                        text: entry.text
                        font: entry.font
                    color: entry.highlighted ? Theme.listSelectionForeground : Theme.textPrimary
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
