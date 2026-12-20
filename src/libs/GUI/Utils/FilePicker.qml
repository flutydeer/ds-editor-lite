import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Dialogs.quickimpl
import "QtCatalog.js" as QtCatalog

Dialogs.FileDialog {
    id: picker
    required property QtObject browser
    required property bool saving
    required property bool multiple
    readonly property FileDialogImpl form: browser.fileForm
    readonly property Item nameField: form?.FileDialogImpl.fileNameTextField ?? null
    readonly property Item locationField: form?.FileDialogImpl.breadcrumbBar?.textField ?? null
    property url initialFile
    property url pendingSave
    readonly property int filterIndex: selectedNameFilter.index

    fileMode: saving ? Dialogs.FileDialog.SaveFile
                     : multiple ? Dialogs.FileDialog.OpenFiles : Dialogs.FileDialog.OpenFile
    popupType: Popup.Item
    options: Dialogs.FileDialog.DontUseNativeDialog | Dialogs.FileDialog.DontConfirmOverwrite
    Component.onCompleted: if (initialFile.toString().length) selectedFile = initialFile
    onNameFieldChanged: {
        if (saving && nameField && !nameField.text.length && initialFile.toString().length)
            nameField.text = browser.fileName(initialFile)
    }
    onRejected: browser.cancel()
    onAccepted: {
        // The location field and the Save button must confirm the same destination.
        if (saving) {
            pendingSave = browser.saveDestination(currentFolder, selectedFile, nameField?.text ?? "")
            if (browser.existingFile(pendingSave))
                overwrite.open()
            else
                browser.selectFiles([pendingSave], picker.filterIndex)
        } else if (multiple)
            browser.selectFiles(selection.acceptedFiles(selectedFiles), picker.filterIndex)
        else
            browser.selectFiles([selectedFile], picker.filterIndex)
    }
    FileListSelection {
        id: selection
        dialog: picker
        form: picker.multiple ? picker.form : null
    }
    function syncName() {
        const file = browser.fileInFolder(currentFolder, nameField.text)
        form.selectedFile = file
        return file
    }
    Connections {
        target: picker.saving ? picker.nameField : null
        function onTextEdited() { picker.syncName() }
        function onEditingFinished() { picker.syncName() }
        function onAccepted() {
            if (!picker.nameField.text.length)
                return
            const file = picker.syncName()
            if (picker.browser.directory(file))
                picker.currentFolder = file
            else
                picker.accept()
        }
    }
    function resolveLocation(event) {
        if (!locationField.preeditText.length && locationField.text.length)
            locationField.text = browser.localPath(browser.fileInFolder(currentFolder, locationField.text))
        event.accepted = false
    }
    Connections {
        target: picker.locationField?.Keys ?? null
        function onReturnPressed(event) { picker.resolveLocation(event) }
        function onEnterPressed(event) { picker.resolveLocation(event) }
    }
    Dialogs.MessageDialog {
        id: overwrite
        parentWindow: picker.parentWindow
        popupType: Popup.Item
        modality: Qt.WindowModal
        title: picker.title
        buttons: Dialogs.MessageDialog.Yes | Dialogs.MessageDialog.No
        text: QtCatalog.fileDialog("%1 already exists.\nDo you want to replace it?")
                  .arg(picker.browser.localPath(picker.pendingSave))
        onAccepted: picker.browser.selectFiles([picker.pendingSave], picker.filterIndex)
        onRejected: Qt.callLater(() => {
            picker.selectedFile = picker.pendingSave
            picker.open()
        })
    }
    PickerAppearance { dialog: picker }
}
