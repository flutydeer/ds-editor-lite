pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: shell
    required property QtObject dialog
    readonly property alias commandAreaHeight: footer.reservedHeight
    readonly property real chromeHeight: header.height + dialog.topMargin + dialog.bottomMargin
                                         + commandAreaHeight
    onChromeHeightChanged: dialog.updateChrome(commandAreaHeight)
    Component.onCompleted: dialog.attachForm(pane, footer.buttonLayout)

    DialogHeader {
        id: header
        width: parent.width
        height: visible ? implicitHeight : 0
        summary: shell.dialog.summary
        visible: summary.heading.text.length > 0 || summary.description.text.length > 0
    }
    Item {
        id: pane
        anchors.top: header.bottom
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: shell.dialog.topMargin
        anchors.bottomMargin: shell.dialog.bottomMargin + footer.topGap
        anchors.leftMargin: shell.dialog.leftMargin
        anchors.rightMargin: shell.dialog.rightMargin
    }
    DialogCommandBar {
        id: footer
        definitions: shell.dialog.commands
        defaultId: shell.dialog.defaultCommand
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        controlFont: shell.dialog.summary.description.font
        onChosen: id => shell.dialog.commandTriggered(id)
    }
}
