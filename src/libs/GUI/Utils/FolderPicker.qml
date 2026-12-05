import QtQuick.Controls
import QtQuick.Dialogs

FolderDialog {
    required property bool embedded
    popupType: embedded ? Popup.Item : Popup.Window
    options: embedded ? FolderDialog.DontUseNativeDialog : 0
}
