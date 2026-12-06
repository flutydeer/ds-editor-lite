pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: form
    required property var dialog
    property var colors: ({})
    property font controlFont
    property var heading: null
    property var description: null
    property string checkBoxText
    property url statusIconSource
    property int statusIconSize: 0
    property string detailedText
    property bool detailsExpanded: false
    property int messageBottomMargin: 12
    readonly property size checkBoxSize: Qt.size(Math.ceil(choice.implicitWidth),
                                                 Math.ceil(choice.implicitHeight))
    readonly property alias checked: choice.checked
    readonly property real detailControlsHeight: detailedText.length > 0
        ? 12 + detailsToggle.height + (detailsExpanded ? 12 + report.height : 0) : 0
    readonly property point origin: Geometry.screenOrigin(form, form.Window.contentItem, Qt.point(0, 0))
    function addCommand(label: string, commandId: int, role: int, accent: bool) {
        footer.addCommand(label, commandId, role, accent)
    }
    function commandsWidth(): real { return footer.preferredWidth() }
    function prepareForShow() {
        footer.prepareForShow()
    }
    Flickable {
        id: details
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: footer.top
        clip: true
        contentWidth: width
        readonly property real summaryHeight: Math.max(header.height,
            form.statusIconSize > 0 ? statusIcon.y + statusIcon.height : 0)
        readonly property real summaryAndChoiceHeight: summaryHeight
            + (form.checkBoxText.length > 0 ? 12 + choice.height
                                            : form.description ? form.messageBottomMargin : 0)
        contentHeight: summaryAndChoiceHeight + form.detailControlsHeight
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        PixelAlignedImage {
            id: statusIcon
            objectName: "messageStatusIcon"
            x: 12
            y: 12
            width: form.statusIconSize
            height: width
            visible: width > 0
            source: form.statusIconSource
            originRoot: form
            rootOrigin: form.origin
        }
        DialogHeader {
            id: header
            x: form.statusIconSize > 0 ? form.statusIconSize + 8 : 0
            width: details.width - x
            height: implicitHeight
            heading: form.heading
            description: form.description
            surface: form.colors["surface.window"]
            windowOrigin: Geometry.screenOrigin(header, form, form.origin)
        }
        DialogCheckBox {
            id: choice
            x: 12
            y: details.summaryHeight + 12
            visible: form.checkBoxText.length > 0
            width: Math.max(0, details.width - 24)
            height: implicitHeight
            text: form.checkBoxText
            colors: form.colors
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
        }
        ThemedTextButton {
            id: detailsToggle
            objectName: "messageDetailsToggle"
            x: 12
            y: details.summaryAndChoiceHeight + 12
            visible: form.detailedText.length > 0
            text: form.detailsExpanded ? qsTranslate("MessageDialog", "Hide Details...")
                                       : qsTranslate("MessageDialog", "Show Details...")
            colors: form.colors
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
            underlyingColor: form.colors["surface.window"]
            focusPolicy: Qt.StrongFocus
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: form.dialog.setDetailsExpanded(!form.detailsExpanded)
        }
        Loader {
            id: report
            x: 12
            y: detailsToggle.y + detailsToggle.height + 12
            width: Math.max(0, details.width - 24)
            height: 100
            active: form.detailedText.length > 0 && form.detailsExpanded
            sourceComponent: Basic.ScrollView {
                contentWidth: availableWidth
                clip: true
                background: Rectangle {
                    radius: 4
                    color: form.colors["surface.input"]
                    border.color: form.colors["control.border.default"]
                }
                Basic.TextArea {
                    id: textArea
                    objectName: "messageDetails"
                    font: form.controlFont
                    text: form.detailedText
                    textFormat: TextEdit.PlainText
                    renderType: TextEdit.NativeRendering
                    color: form.colors["control.foreground.default"]
                    selectionColor: form.colors["selection.textFill"]
                    selectedTextColor: form.colors["selection.text"]
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    TextEditContext { editor: textArea }
                    padding: 8
                    background: null
                }
            }
        }
    }
    DialogCommandBar {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        colors: form.colors
        controlFont: form.controlFont
        originRoot: form
        rootOrigin: form.origin
        onChosen: commandId => form.dialog.choose(commandId)
    }
}
