import QtQuick

QtObject {
    id: semantics
    required property Item canvas

    Component.onCompleted: {
        canvas.Accessible.role = Accessible.Canvas
        canvas.Accessible.focusable = true
        canvas.Accessible.name = Qt.binding(function() {
            return semantics.canvas ? semantics.canvas.accessibleLabel : ""
        })
        canvas.Accessible.description = Qt.binding(function() {
            return semantics.canvas ? semantics.canvas.accessibleDescription : ""
        })
    }
}
