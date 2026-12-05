pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Dialogs.quickimpl

// Qt Quick's FileDialog keeps a single selected row in OpenFiles mode (QTBUG-92585).
Item {
    id: selection
    required property Dialogs.FileDialog dialog
    property ListView listView
    parent: listView?.contentItem ?? null
    anchors.fill: parent
    z: 2

    property FileDialogImpl nativeDialog
    readonly property var entries: listView?.model ?? null
    readonly property bool listFocused: !!nativeDialog && listView.activeFocus
    property var selectedRows: null
    property int anchor: -1
    property bool movingCurrent: false

    function bindDelegates() {
        if (!listView)
            return
        for (const delegate of listView.contentItem.children) {
            if (!(delegate instanceof FileDialogDelegate))
                continue
            nativeDialog = delegate.dialog as FileDialogImpl
            const view = listView
            delegate.highlighted = Qt.binding(() => selectedRows === null
                                                  ? view.currentItem === delegate
                                                  : selectedRows.has(delegate.index))
        }
    }
    function reset(clearTarget = false) {
        if (clearTarget && selectedRows !== null && nativeDialog)
            nativeDialog.selectedFile = ""
        selectedRows = null
        anchor = -1
    }
    function setRows(rows, current) {
        if (!nativeDialog)
            return
        selectedRows = rows
        movingCurrent = true
        const currentChanged = listView.currentIndex !== current
        if (currentChanged) {
            listView.currentIndex = current
            listView.positionViewAtIndex(current, ListView.Contain)
        }
        if (currentChanged || !listView.activeFocus)
            listView.currentItem?.forceActiveFocus()
        movingCurrent = false

        // Keep the native Open action pointed at a selected file, even when the
        // focused row is a directory, and let it handle ordinary folder navigation.
        let target = ""
        for (const row of rows) {
            if (!entries.get(row, "fileIsDir") || rows.size === 1) {
                target = entries.get(row, "fileUrl")
                break
            }
        }
        nativeDialog.selectedFile = target
    }
    function extendTo(row, additive) {
        if (anchor < 0) {
            const nativeRow = entries.indexOf(nativeDialog.selectedFile)
            anchor = nativeRow < 0 ? row : nativeRow
        }
        const rows = new Set(additive ? selectedRows : null)
        const first = Math.min(anchor, row)
        const last = Math.max(anchor, row)
        for (let index = first; index <= last; ++index)
            rows.add(index)
        setRows(rows, row)
    }
    function toggle(row) {
        const rows = new Set(selectedRows)
        if (selectedRows === null) {
            const nativeRow = entries.indexOf(nativeDialog.selectedFile)
            if (nativeRow >= 0)
                rows.add(nativeRow)
        }
        if (!rows.delete(row))
            rows.add(row)
        anchor = row
        setRows(rows, row)
    }
    function extendBy(step) {
        if (!listView.count)
            return
        const current = selectedRows === null ? entries.indexOf(nativeDialog.selectedFile)
                                             : listView.currentIndex
        extendTo(Math.max(0, Math.min(current + step, listView.count - 1)), false)
    }
    function selectAll() {
        if (!listView.count)
            return
        const rows = new Set()
        for (let row = 0; row < listView.count; ++row)
            rows.add(row)
        setRows(rows, Math.max(0, listView.currentIndex))
    }
    function acceptedFiles(nativeFiles) {
        if (selectedRows === null)
            return nativeFiles
        return Array.from(selectedRows).sort((first, second) => first - second)
                    .filter(row => row < listView.count && !entries.get(row, "fileIsDir"))
                    .map(row => entries.get(row, "fileUrl"))
    }

    onListViewChanged: {
        reset()
        nativeDialog = null
        Qt.callLater(bindDelegates)
    }
    Connections {
        target: selection.parent
        function onChildrenChanged() { Qt.callLater(selection.bindDelegates) }
    }
    Connections {
        target: selection.listView
        function onCurrentIndexChanged() {
            if (!selection.movingCurrent)
                selection.reset()
        }
    }
    Connections {
        target: selection.dialog
        function onCurrentFolderChanged() { selection.reset() }
    }
    Connections {
        target: selection.nativeDialog?.selectedNameFilter ?? null
        function onGlobsChanged() { selection.reset(true) }
    }
    Connections {
        target: selection.entries
        function onModelReset() { selection.reset(true) }
        function onRowsInserted() { selection.reset(true) }
        function onRowsRemoved() { selection.reset(true) }
        function onRowsMoved() { selection.reset(true) }
        function onLayoutChanged() { selection.reset(true) }
    }
    Connections {
        target: selection.nativeDialog?.FileDialogImpl.breadcrumbBar?.textField ?? null
        function onTextEdited() { selection.reset() }
    }
    Connections {
        target: selection.nativeDialog?.FileDialogImpl.fileNameTextField ?? null
        function onTextEdited() { selection.reset() }
    }

    MouseArea {
        anchors.fill: parent
        enabled: !!selection.nativeDialog
        property int pressedRow: -1
        onPressed: mouse => {
            pressedRow = selection.listView.indexAt(mouse.x, mouse.y)
            const modifiers = mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)
            mouse.accepted = pressedRow >= 0 && modifiers !== Qt.NoModifier
            if (!modifiers && pressedRow >= 0)
                selection.reset()
        }
        onClicked: mouse => {
            if (pressedRow !== selection.listView.indexAt(mouse.x, mouse.y))
                return
            if (mouse.modifiers & Qt.ShiftModifier)
                selection.extendTo(pressedRow, !!(mouse.modifiers & Qt.ControlModifier))
            else
                selection.toggle(pressedRow)
        }
    }
    Shortcut {
        sequences: [StandardKey.SelectAll]
        enabled: selection.listFocused
        onActivated: selection.selectAll()
    }
    Shortcut {
        sequence: "Shift+Up"
        enabled: selection.listFocused
        onActivated: selection.extendBy(-1)
    }
    Shortcut {
        sequence: "Shift+Down"
        enabled: selection.listFocused
        onActivated: selection.extendBy(1)
    }
    Shortcut {
        sequence: "Ctrl+Space"
        enabled: selection.listFocused && selection.listView.currentIndex >= 0
        onActivated: selection.toggle(selection.listView.currentIndex)
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: selection.listFocused && selection.selectedRows !== null
        onActivated: selection.nativeDialog.FileDialogImpl.buttonBox.standardButton(DialogButtonBox.Open)?.click()
    }
}
