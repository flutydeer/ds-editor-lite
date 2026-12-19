pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: field
    property var menuStep: null
    readonly property alias editContext: context
    readonly property bool editingFocus: activeFocus || editContext.visible
    readonly property color surface: editingFocus ? Theme.surfaceInput : Theme.controlFillDefault
    implicitHeight: UiMetrics.controlHeight
    leftPadding: 11
    rightPadding: 9
    topPadding: 0
    bottomPadding: 0
    selectByMouse: true
    color: Theme.controlForegroundDefault
    placeholderTextColor: Qt.rgba(color.r, color.g, color.b, color.a / 2)
    selectionColor: Theme.selectionTextFill
    selectedTextColor: Theme.selectionText
    TextEditContext { id: context; editor: field; step: field.menuStep }
    background: FieldBackground {
        fill: field.surface
        editing: field.editingFocus
    }
}
