pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: form
    required property var dialog
    required property int platformLayout
    property var colors: ({})
    property font controlFont
    property var heading: null
    property var description: null
    property string checkBoxText
    property int messageBottomMargin: 12
    readonly property size checkBoxSize: Qt.size(Math.ceil(choice.implicitWidth),
                                                 Math.ceil(choice.implicitHeight))
    readonly property alias checked: choice.checked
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
        contentHeight: header.height + (choice.visible ? 12 + choice.height
                                                       : form.description ? form.messageBottomMargin : 0)
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        DialogHeader {
            id: header
            width: details.width
            height: implicitHeight
            heading: form.heading
            description: form.description
            surface: form.colors["surface.window"]
            windowOrigin: Geometry.screenOrigin(header, form, form.origin)
        }
        DialogCheckBox {
            id: choice
            x: 12
            y: header.height + 12
            visible: form.checkBoxText.length > 0
            width: Math.max(0, details.width - 24)
            height: implicitHeight
            text: form.checkBoxText
            colors: form.colors
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
        }
    }
    DialogCommandBar {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        colors: form.colors
        controlFont: form.controlFont
        platformLayout: form.platformLayout
        originRoot: form
        rootOrigin: form.origin
        onChosen: commandId => form.dialog.choose(commandId)
    }
}
