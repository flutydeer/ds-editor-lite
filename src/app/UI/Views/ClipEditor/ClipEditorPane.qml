pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: pane
    anchors.fill: parent
    property bool hasClip
    property string placeholderText
    property font placeholderFont
    property color placeholderColor
    property point renderOrigin
    readonly property alias editorSlot: editor

    Item {
        id: editor
        anchors {
            fill: parent
            leftMargin: 1
            rightMargin: 1
            bottomMargin: 1
        }
    }
    ScreenLabel {
        objectName: "clipEditorPlaceholder"
        anchors.fill: editor
        visible: !pane.hasClip
        text: pane.placeholderText
        font: pane.placeholderFont
        color: pane.placeholderColor
        horizontalAlignment: Qt.AlignHCenter
        originRoot: pane.Window.window ? pane.Window.window.contentItem : pane
        rootOrigin: pane.renderOrigin
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
