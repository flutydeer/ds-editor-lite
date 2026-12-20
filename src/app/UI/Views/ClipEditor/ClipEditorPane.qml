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
        anchors.fill: parent
    }
    ThemedLabel {
        objectName: "clipEditorPlaceholder"
        anchors.fill: editor
        visible: !pane.hasClip
        text: qsTranslate("ClipEditorView", "Please select a clip to edit")
        font: UiMetrics.labelFont(ControlStyle.controlFont, UiMetrics.emphasisPixels)
        color: Theme.controlForegroundDisabled
        horizontalAlignment: Qt.AlignHCenter
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
