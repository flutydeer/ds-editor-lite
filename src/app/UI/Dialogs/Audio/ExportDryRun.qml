pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic
import ".."

ExportForm {
    id: page
    required property var files
    required property var warnings
    signal accepted()
    implicitWidth: 600
    implicitHeight: 400
    minimumContentWidth: 180
    minimumContentHeight: 120
    component Results: Basic.GroupBox {
        id: group
        required property var rows
        required property bool files
        property alias list: list
        font: page.controlFont
        padding: 10
        topPadding: label.implicitHeight + 8
        Binding on rightPadding {
            value: group.padding + verticalBar.gutter
            delayed: true
        }
        bottomPadding: padding + horizontalBar.gutter
        readonly property real widestFile: files ? rows.reduce((width, row) =>
            Math.max(width, Math.ceil(titleMetrics.advanceWidth(row.path)) + 22
                            + (row.warning ? 20 : 0)), 0) : 0
        FontMetrics {
            id: titleMetrics
            font: group.font
        }
        label: ScreenLabel {
            id: heading
            x: 0; y: 0
            width: Math.min(group.width, Math.max(implicitWidth,
                            Math.ceil(titleMetrics.advanceWidth(group.title + " "))))
            height: implicitHeight
            text: group.title; font: group.font
            horizontalAlignment: Qt.AlignHCenter
            color: page.colors["text.primary"]
            originRoot: page; rootOrigin: page.rootOrigin
            backgroundColor: page.colors["surface.window"]
        }
        background: Rectangle {
            x: heading.width
            y: 8
            width: Math.max(0, group.width - x)
            height: 1
            color: page.colors["border.default"]
        }
        contentItem: ListView {
            id: list
            clip: true
            model: group.rows
            contentWidth: Math.max(width, group.widestFile)
            flickableDirection: Flickable.HorizontalAndVerticalFlick
            Basic.ScrollBar.vertical: ScrollAreaBar {
                id: verticalBar
                viewport: list
                colors: page.colors
                needed: list.contentHeight > group.height - group.topPadding - group.padding
                        - (group.widestFile > group.width - 2 * group.padding ? horizontalBar.extent : 0)
            }
            Basic.ScrollBar.horizontal: ScrollAreaBar {
                id: horizontalBar
                viewport: list
                colors: page.colors
                needed: group.widestFile > list.width
            }
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                readonly property string text: group.files ? modelData.path : modelData
                readonly property string warning: group.files ? modelData.warning : text
                objectName: (group.files ? "audioExportPlanFile-" : "audioExportPlanWarning-") + index
                width: list.contentWidth
                height: Math.max(16, description.implicitHeight) + 4
                Accessible.role: Accessible.ListItem
                Accessible.name: text
                Accessible.description: warning
                Image {
                    id: icon
                    objectName: "audioExportPlanWarningIcon"
                    visible: entry.warning.length > 0
                    x: 2; anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16
                    source: page.warningIcon; fillMode: Image.PreserveAspectFit
                }
                ScreenLabel {
                    id: description
                    x: icon.visible ? icon.x + 20 : 2
                    width: Math.max(0, parent.width - x - 2)
                    height: parent.height
                    text: entry.text; font: page.controlFont
                    color: page.colors["text.primary"]
                    wrap: !group.files
                    originRoot: page; rootOrigin: page.rootOrigin
                    backgroundColor: page.colors["surface.window"]
                }
                HoverHandler { id: hover }
                ScreenToolTip {
                    parent: entry; colors: page.colors; pointerPosition: hover.point.position
                    text: entry.warning; visible: group.files && text.length > 0 && hover.hovered
                }
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 11
        spacing: 6
        Results {
            list.objectName: "audioExportPlanFiles"
            title: qsTranslate("Audio::Internal::AudioExportDialog", "File List")
            rows: page.files; files: true
            Layout.fillWidth: true; Layout.fillHeight: true
        }
        Results {
            list.objectName: "audioExportPlanWarnings"
            title: qsTranslate("Audio::Internal::AudioExportDialog", "Warnings")
            visible: page.warnings.length > 0
            rows: page.warnings; files: false
            Layout.fillWidth: true; Layout.fillHeight: true
        }
        ThemedTextButton {
            objectName: "audioExportPlanOkay"
            text: qsTranslate("Audio::Internal::AudioExportDialog", "OK")
            font: page.controlFont
            originRoot: page; rootOrigin: page.rootOrigin; colors: page.colors
            underlyingColor: page.colors["surface.window"]
            Layout.alignment: Qt.AlignRight
            onClicked: page.accepted()
        }
    }
    Keys.onReturnPressed: page.accepted()
    Keys.onEnterPressed: page.accepted()
}
