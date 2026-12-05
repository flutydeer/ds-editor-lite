pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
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
    readonly property alias checked: choice.checked
    readonly property point origin: Geometry.screenOrigin(form, form.Window.contentItem, Qt.point(0, 0))
    function addCommand(label: string, commandId: int, role: int, accent: bool) {
        const item = command.createObject(form, { text: label, commandId: commandId,
                                                   commandRole: role, highlighted: accent })
        footer.addItem(item)
        if (footer.count === 1)
            footer.defaultButton = item
    }
    function prepareForShow() {
        footer.ensurePolished()
        footer.contentItem.forceLayout()
        if (footer.defaultButton)
            footer.defaultButton.forceActiveFocus(Qt.OtherFocusReason)
    }
    Component {
        id: command
        ThemedTextButton {
            required property int commandId
            required property int commandRole
            Basic.DialogButtonBox.buttonRole: commandRole
            implicitWidth: contentItem.implicitWidth + 24
            outlined: false
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
            colors: form.colors
            underlyingColor: Qt.tint(form.colors["surface.window"], form.colors["overlay.scrim"])
            underlay: fill
            onClicked: form.dialog.choose(commandId)
        }
    }
    Flickable {
        id: details
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: footer.top
        clip: true
        contentWidth: width
        contentHeight: header.height + (choice.visible ? 12 + choice.height : 0)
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
    Basic.DialogButtonBox {
        id: footer
        objectName: "DialogButtonBox"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: count > 0
        height: visible ? 52 : 0
        spacing: 12
        padding: 12
        alignment: Qt.AlignRight | Qt.AlignVCenter
        buttonLayout: form.platformLayout
        background: Rectangle { color: form.colors["overlay.scrim"] }
    }
}
