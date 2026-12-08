pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: field
    required property var colors
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: colors["surface.panel"]
    property var menuStep: null
    readonly property alias editContext: context
    readonly property bool editingFocus: activeFocus || editContext.visible
    readonly property color surface: colors[editingFocus ? "surface.input" : "control.fill.default"]
    implicitHeight: 28
    leftPadding: 11
    rightPadding: 9
    topPadding: 0
    bottomPadding: 0
    selectByMouse: true
    renderType: Text.NativeRendering
    color: colors["control.foreground.default"]
    placeholderTextColor: "transparent"
    selectionColor: colors["selection.textFill"]
    selectedTextColor: colors["selection.text"]
    TextEditContext { id: context; editor: field; step: field.menuStep }
    FontMetrics { id: metrics; font: field.font }
    ScreenLabel {
        x: field.leftPadding
        y: Math.floor((field.height - height + 1) / 2)
        width: Math.max(0, field.width - field.leftPadding - field.rightPadding)
        // Round ascent and descent separately when centering the text in whole pixels.
        height: Math.max(Math.round(metrics.ascent) + Math.round(metrics.descent),
                         Math.round(metrics.boundingRect(text).height))
        visible: !field.length && !field.preeditText.length
        text: field.placeholderText
        font: field.font
        color: Qt.rgba(field.color.r, field.color.g, field.color.b, field.color.a / 2)
        elide: Qt.ElideRight
        backgroundColor: Qt.tint(field.underlyingColor, field.surface)
        originRoot: field.originRoot
        rootOrigin: field.rootOrigin
    }
    background: ScreenControlShape {
        radius: 4
        originRoot: field.originRoot
        rootOrigin: field.rootOrigin
        fill: field.surface
        stroke: field.colors["control.border.default"]
        bottomStroke: field.colors[field.editingFocus ? "control.border.focus" : "border.strong"]
    }
}
