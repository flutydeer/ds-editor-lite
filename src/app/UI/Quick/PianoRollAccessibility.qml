import QtQuick

QtObject {
    id: semantics
    required property Item canvas

    Component.onCompleted: {
        canvas.Accessible.role = Accessible.Canvas
        canvas.Accessible.focusable = true
    }

    readonly property Binding nameBinding: Binding {
        target: semantics.canvas?.Accessible ?? null
        property: "name"
        value: semantics.canvas?.accessibleLabel ?? ""
        restoreMode: Binding.RestoreNone
    }
    readonly property Binding descriptionBinding: Binding {
        target: semantics.canvas?.Accessible ?? null
        property: "description"
        value: semantics.canvas?.accessibleDescription ?? ""
        restoreMode: Binding.RestoreNone
    }
}
