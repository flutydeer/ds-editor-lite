import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

FolderDialog {
    id: picker
    required property bool embedded
    required property var fallbackColors
    property QtObject fallbackWindow: null
    popupType: embedded ? Popup.Item : Popup.Window
    options: embedded ? FolderDialog.DontUseNativeDialog : 0

    Palette {
        id: editorPalette
        window: picker.fallbackColors.window
        windowText: picker.fallbackColors.text
        base: picker.fallbackColors.base
        alternateBase: picker.fallbackColors.raised
        text: picker.fallbackColors.text
        button: Qt.tint(window, picker.fallbackColors.button)
        buttonText: picker.fallbackColors.text
        light: picker.fallbackColors.raised
        midlight: picker.fallbackColors.base
        mid: picker.fallbackColors.border
        dark: picker.fallbackColors.border
        shadow: picker.fallbackColors.shadow
        placeholderText: picker.fallbackColors.secondaryText
        // The folder list tints its row background again, using the same text role as the path field.
        highlight: Qt.tint(window, picker.fallbackColors.selectionFill)
        highlightedText: picker.fallbackColors.text
        disabled.windowText: picker.fallbackColors.disabledText
        disabled.buttonText: picker.fallbackColors.disabledText
        disabled.text: picker.fallbackColors.disabledText
    }

    Binding {
        target: picker.fallbackWindow
        property: "palette"
        value: editorPalette
        when: picker.fallbackWindow !== null
    }

    Binding {
        target: picker.fallbackWindow
        property: "color"
        value: editorPalette.window
        when: picker.embedded && picker.fallbackWindow !== null
    }
}
