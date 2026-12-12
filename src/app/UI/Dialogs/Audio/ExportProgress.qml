pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import ".."
import "../ScreenGeometry.js" as Geometry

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
            ScreenLabel {
                id: phaseLabel
                objectName: "audioExportPhase"
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - (warningToggle.visible ? warningToggle.width + 6 : 0))
                height: implicitHeight
                text: form.exporter.phase
                font: form.controlFont
                color: Theme.textPrimary
                backgroundColor: Theme.surfaceWindow
                originRoot: form
                rootOrigin: form.rootOrigin
                wrap: true
                elide: Qt.ElideNone
            }
            Basic.ToolButton {
                id: warningToggle
                objectName: "audioExportWarningsToggle"
                visible: form.exporter.warnings.length > 0
                checkable: true
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                padding: 6
                Accessible.name: form.exporter.warningCountText
                contentItem: Image { source: form.warningIcon; fillMode: Image.PreserveAspectFit }
                background: ScreenControlShape {
                    originRoot: form
                    rootOrigin: form.rootOrigin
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
        Basic.ProgressBar {
            id: bar
            objectName: "audioExportProgress"
            width: parent.width
            height: 4
            anchors.top: phaseRow.bottom
            anchors.topMargin: 12
            from: 0
            to: 100
            value: form.exporter.progress
            padding: 0
            background: null
            contentItem: null
            readonly property int taskStatus: form.exporter.taskStatus
            readonly property color statusColor: taskStatus === 2 ? Theme.statusError
                                                             : taskStatus === 1 ? Theme.statusWarning : Theme.accentDefault
            property real paintedValue: value
            Accessible.role: Accessible.ProgressBar
            Accessible.name: form.exporter.phase
            Behavior on paintedValue {
                NumberAnimation { duration: form.motionDuration; easing.type: Easing.OutQuart }
            }
            ScreenProgressRaster {
                readonly property point offset: Geometry.screenOrigin(bar, form, form.rootOrigin)
                readonly property point snap: Geometry.snapOffset(Qt.point(offset.x - 1, offset.y - 1),
                                                                   form.rootOrigin, Screen.devicePixelRatio)
                x: -1 + snap.x
                y: -1 + snap.y
                width: bar.width + 2
                height: bar.height + 2
                pixelOffset: Geometry.paintOffset(form.rootOrigin, snap, Screen.devicePixelRatio)
                progress: bar.paintedValue / 100
                track: Theme.controlForegroundDisabled
                total: bar.statusColor
                secondary: bar.taskStatus === 0 ? Theme.accentHover : bar.statusColor
                currentTask: bar.taskStatus === 0 ? Theme.statusInfo : bar.statusColor
            }
        }
        ListView {
            id: warnings
            objectName: "audioExportWarnings"
            visible: warningToggle.checked && warningToggle.visible
            anchors.top: bar.bottom
            anchors.topMargin: 12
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
                spacing: 4
                Image { source: form.warningIcon; Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
                ScreenLabel {
                    Layout.fillWidth: true
                    text: parent.modelData
                    font: form.controlFont
                    originRoot: form
                    rootOrigin: form.rootOrigin
                    color: Theme.textPrimary
                    backgroundColor: Theme.surfaceWindow
                    elide: Qt.ElideNone
                    wrap: true
                }
            }
        }
    }
}
