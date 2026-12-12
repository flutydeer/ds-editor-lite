pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: pane
    anchors.fill: parent
    required property QtObject controller
    readonly property bool hasClip: controller.hasClip
    Component.onCompleted: controller.attachEditor(editor)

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
        text: qsTranslate("ClipEditorView", "Please select a clip to edit")
        font: {
            const font = ScreenControlStyle.controlFont
            font.pixelSize = 14
            return font
        }
        color: Theme.controlForegroundDisabled
        horizontalAlignment: Qt.AlignHCenter
        originRoot: pane.Window.window ? pane.Window.window.contentItem : pane
        rootOrigin: Qt.point(0, 0)
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
