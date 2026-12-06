pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

Ui.ScreenControlShape {
    id: frame
    required property var colors
    required property font controlFont
    property alias editorName: input.objectName
    property alias text: input.text
    property alias readOnly: input.readOnly
    property alias placeholderText: input.placeholderText
    property string accessibleName
    signal edited(string value)
    fill: colors["surface.input"]
    stroke: colors["control.border.default"]
    Basic.ScrollView {
        anchors.fill: parent
        anchors.margins: 3
        contentWidth: availableWidth
        clip: true
        Basic.TextArea {
            id: input
            Accessible.name: frame.accessibleName
            selectByMouse: true
            Ui.TextEditContext { editor: input }
            font.family: frame.controlFont.family
            font.pointSize: 9
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            renderType: Text.NativeRendering
            color: frame.colors["text.primary"]
            placeholderTextColor: Qt.rgba(color.r, color.g, color.b, 0.5)
            selectedTextColor: frame.colors["selection.text"]
            selectionColor: frame.colors["selection.textFill"]
            padding: 4; leftPadding: 4
            background: null
            onTextEdited: frame.edited(text)
        }
    }
}
