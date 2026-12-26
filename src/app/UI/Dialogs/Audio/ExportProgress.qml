pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import ".."

ExportForm {
    id: form
    required property QtObject exporter
    implicitWidth: 396
    implicitHeight: phaseRow.height + 12 + bar.height
                    + (warnings.visible ? 12 + 192 : 0)
    minimumContentHeight: implicitHeight - (warnings.visible ? 72 : 0)
    Item {
        anchors.fill: parent
        Item {
            id: phaseRow
            width: parent.width
            height: Math.max(phaseLabel.implicitHeight, warningToggle.visible ? warningToggle.height : 0)
            ThemedLabel {
                id: phaseLabel
                objectName: "audioExportPhase"
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - (warningToggle.visible ? warningToggle.width + 6 : 0))
                height: implicitHeight
                text: form.exporter.phase
                font: form.controlFont
                color: Theme.textPrimary
                wrapMode: Text.WordWrap
                elide: Qt.ElideNone
            }
            Basic.ToolButton {
                id: warningToggle
                objectName: "audioExportWarningsToggle"
                visible: form.exporter.warnings.length > 0
                checkable: true
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: UiMetrics.controlHeight
                height: UiMetrics.controlHeight
                padding: 6
                Accessible.name: form.exporter.warningCountText
                contentItem: Image { source: form.warningIcon; fillMode: Image.PreserveAspectFit }
                background: ControlSurface {
                    fill: warningToggle.down || warningToggle.checked ? Theme.controlFillPressed
                          : warningToggle.hovered ? Theme.controlFillHover : "transparent"
                }
                ScreenToolTip {
                    parent: warningToggle
                    pointerPosition: hover.point.position
                    text: form.exporter.warningCountText
                    visible: hover.hovered
                }
                HoverHandler { id: hover }
            }
        }
        TaskProgressBar {
            id: bar
            objectName: "audioExportProgress"
            width: parent.width
            height: 4
            anchors.top: phaseRow.bottom
            anchors.topMargin: UiMetrics.sectionSpacing
            progressValue: form.exporter.progress
            taskStatus: form.exporter.taskStatus
            motionDuration: form.motionDuration
            Accessible.name: form.exporter.phase
        }
        ListView {
            id: warnings
            ScrollGesture { viewport: warnings }
            objectName: "audioExportWarnings"
            visible: warningToggle.checked && warningToggle.visible
            anchors.top: bar.bottom
            anchors.topMargin: UiMetrics.sectionSpacing
            anchors.bottom: parent.bottom
            width: Math.max(0, parent.width - warningBar.gutter)
            clip: true
            model: form.exporter.warnings
            Basic.ScrollBar.vertical: ScrollAreaBar {
                id: warningBar
                viewport: warnings
            }
            delegate: RowLayout {
                required property string modelData
                width: warnings.width
                spacing: UiMetrics.tightSpacing
                Image { source: form.warningIcon; Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
                ThemedLabel {
                    Layout.fillWidth: true
                    text: parent.modelData
                    font: form.controlFont
                    color: Theme.textPrimary
                    elide: Qt.ElideNone
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
