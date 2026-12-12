import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

FolderDialog {
    id: picker
    required property QtObject browser
    popupType: Popup.Item
    options: FolderDialog.DontUseNativeDialog
    onAccepted: browser.selectFiles([selectedFolder], 0)
    onRejected: browser.cancel()
    PickerAppearance { dialog: picker }
}
