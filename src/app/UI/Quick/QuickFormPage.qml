pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: shell
    required property var dialog
    required property font controlFont
    required property var formMargins
    property var heading: null
    property var description: null
    readonly property alias formPane: pane
    readonly property alias commandLayout: footer.buttonLayout
    readonly property alias commandAreaHeight: footer.reservedHeight
    readonly property real chromeHeight: header.height + formMargins.top + formMargins.bottom
                                        + commandAreaHeight
    readonly property point origin: Geometry.screenOrigin(shell, shell.Window.contentItem, Qt.point(0, 0))
    readonly property point formOrigin: Geometry.screenOrigin(pane, shell, shell.origin)

    DialogHeader {
        id: header
        width: parent.width
        height: visible ? implicitHeight : 0
        visible: !!shell.heading || !!shell.description
        heading: shell.heading
        description: shell.description
        surface: shell.dialog.dialogColors["surface.window"]
        windowOrigin: shell.origin
    }
    Item {
        id: pane
        anchors.top: header.bottom
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: shell.formMargins.top
        anchors.bottomMargin: shell.formMargins.bottom + footer.topGap
        anchors.leftMargin: shell.formMargins.left
        anchors.rightMargin: shell.formMargins.right
    }
    DialogCommandBar {
        id: footer
        definitions: shell.dialog.commands
        defaultId: shell.dialog.defaultCommand
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        colors: shell.dialog.dialogColors
        controlFont: shell.controlFont
        originRoot: shell
        rootOrigin: shell.origin
        onChosen: id => shell.dialog.commandTriggered(id)
    }
}
