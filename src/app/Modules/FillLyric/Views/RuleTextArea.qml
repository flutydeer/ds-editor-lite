pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

Ui.ScreenControlShape {
    id: frame
    required property font controlFont
    property alias editorName: input.objectName
    property alias text: input.text
    property alias readOnly: input.readOnly
    property alias placeholderText: input.placeholderText
    property string accessibleName
    signal edited(string value)
    fill: Theme.surfaceInput
    stroke: Theme.controlBorderDefault
    Ui.FormScrollView {
        anchors.fill: parent
        anchors.margins: 3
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
            color: Theme.textPrimary
            placeholderTextColor: Qt.rgba(color.r, color.g, color.b, 0.5)
            selectedTextColor: Theme.selectionText
            selectionColor: Theme.selectionTextFill
            padding: 4; leftPadding: 4
            background: null
            onTextEdited: frame.edited(text)
        }
    }
}
