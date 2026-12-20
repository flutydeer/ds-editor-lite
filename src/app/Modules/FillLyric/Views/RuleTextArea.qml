pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import "qrc:/ui" as Ui

Ui.ControlSurface {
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
        id: scroll
        anchors.fill: parent
        anchors.margins: 3
        Ui.ThemedTextArea {
            id: input
            scrollView: scroll
            Accessible.name: frame.accessibleName
            font.family: frame.controlFont.family
            font.pointSize: UiMetrics.ruleTextPoints
            placeholderTextColor: Qt.rgba(color.r, color.g, color.b, 0.5)
            padding: 4; leftPadding: 4
            onTextEdited: frame.edited(text)
        }
    }
}
