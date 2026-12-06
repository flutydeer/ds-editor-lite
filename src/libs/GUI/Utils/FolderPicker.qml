import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

FolderDialog {
    id: picker
    required property QtObject browser
    required property var fallbackColors
    popupType: Popup.Item
    options: FolderDialog.DontUseNativeDialog
    onAccepted: browser.selectFiles([selectedFolder])
    onRejected: browser.cancel()
    PickerAppearance {
        colors: picker.fallbackColors
        window: picker.parentWindow
        fillWindow: true
    }
}
