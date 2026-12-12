pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: shell
    required property QtObject dialog
    readonly property var formMargins: dialog.formMargins
    readonly property alias formPane: pane
    readonly property alias commandLayout: footer.buttonLayout
    readonly property alias commandAreaHeight: footer.reservedHeight
    readonly property real chromeHeight: header.height + formMargins.top + formMargins.bottom
                                         + commandAreaHeight
    onChromeHeightChanged: dialog.formMetricsChanged()
    readonly property point origin: Geometry.sceneOrigin(shell)

    DialogHeader {
        id: header
        width: parent.width
        height: visible ? implicitHeight : 0
        summary: shell.dialog.summary
        visible: summary.heading.text.length > 0 || summary.description.text.length > 0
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
        controlFont: shell.dialog.summary.description.font
        originRoot: shell
        rootOrigin: shell.origin
        onChosen: id => shell.dialog.commandTriggered(id)
    }
}
