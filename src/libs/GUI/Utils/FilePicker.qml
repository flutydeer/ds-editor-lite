import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs

Dialogs.FileDialog {
    id: picker
    required property QtObject browser
    required property bool saving
    required property bool multiple
    required property var fallbackColors
    property Item fileListView: null
    property url initialFile
    readonly property int filterIndex: selectedNameFilter.index

    fileMode: saving ? Dialogs.FileDialog.SaveFile
                     : multiple ? Dialogs.FileDialog.OpenFiles : Dialogs.FileDialog.OpenFile
    popupType: Popup.Item
    options: Dialogs.FileDialog.DontUseNativeDialog | Dialogs.FileDialog.DontConfirmOverwrite
    Component.onCompleted: if (initialFile.toString().length) selectedFile = initialFile
    onRejected: browser.cancel()
    onAccepted: {
        // The location field and the Save button must confirm the same destination.
        if (saving && browser.existingFile(selectedFile))
            overwrite.open()
        else if (multiple)
            browser.selectFiles(selection.acceptedFiles(selectedFiles))
        else
            browser.selectFiles([selectedFile])
    }
    FileListSelection { id: selection; dialog: picker; listView: picker.fileListView }
    Dialogs.MessageDialog {
        id: overwrite
        parentWindow: picker.parentWindow
        popupType: Popup.Item
        modality: Qt.WindowModal
        title: picker.title
        buttons: Dialogs.MessageDialog.Yes | Dialogs.MessageDialog.No
        text: qsTranslate("QFileDialog", "%1 already exists.\nDo you want to replace it?")
                  .arg(picker.browser.localPath(picker.selectedFile))
        onAccepted: picker.browser.selectFiles([picker.selectedFile])
        onRejected: Qt.callLater(() => picker.open())
    }
    PickerAppearance {
        colors: picker.fallbackColors
        window: picker.parentWindow
        fillWindow: true
    }
}
