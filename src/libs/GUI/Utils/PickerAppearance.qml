import QtQuick
import QtQuick.Controls

QtObject {
    id: appearance
    required property QtObject dialog
    readonly property QtObject window: dialog.parentWindow
    readonly property var colors: dialog.browser.colors
    readonly property Connections requests: Connections {
        target: appearance.dialog.browser
        function onOpenRequested() {
            const picker = appearance.dialog
            picker.open()
            if (!picker.visible) picker.browser.cancel()
        }
        function onRejectRequested() {
            if (appearance.dialog.visible) appearance.dialog.reject()
        }
    }
    readonly property Palette editorPalette: Palette {
        window: appearance.colors.window
        windowText: appearance.colors.text
        base: appearance.colors.base
        alternateBase: appearance.colors.raised
        text: appearance.colors.text
        button: Qt.tint(window, appearance.colors.button)
        buttonText: appearance.colors.text
        light: appearance.colors.raised
        midlight: appearance.colors.base
        mid: appearance.colors.border
        dark: appearance.colors.border
        shadow: appearance.colors.shadow
        placeholderText: appearance.colors.secondaryText
        highlight: Qt.tint(window, appearance.colors.selectionFill)
        highlightedText: appearance.colors.text
        disabled.windowText: appearance.colors.disabledText
        disabled.buttonText: appearance.colors.disabledText
        disabled.text: appearance.colors.disabledText
    }
    readonly property Binding windowPalette: Binding {
        target: appearance.window
        property: "palette"
        value: appearance.editorPalette
        when: appearance.window !== null
    }
    readonly property Binding windowColor: Binding {
        target: appearance.window
        property: "color"
        value: appearance.editorPalette.window
        when: appearance.window !== null
    }
}
