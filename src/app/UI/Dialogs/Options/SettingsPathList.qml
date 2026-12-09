pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

Item {
    id: control
    required property Item form
    required property var setting
    objectName: setting.name
    implicitWidth: setting.width || 366
    implicitHeight: 192
    readonly property var paths: form.settingValues[setting.key] || []
    FontMetrics { id: metrics; font: control.form.panel.controlFont }
    // The path delegate includes its 28px grip allowance and 50px of styled text insets.
    readonly property real widestPath: paths.reduce((width, path) =>
        Math.max(width, Math.ceil(metrics.advanceWidth(path)) + 78), 0)
    property var selected: []
    property int anchor: -1
    property int editing: -1
    property int dragRow: -1
    property int dropRow: -1
    property string draft: ""

    function select(row, modifiers) {
        if ((modifiers & Qt.ShiftModifier) && anchor >= 0) {
            let range = []
            for (let i = Math.min(row, anchor); i <= Math.max(row, anchor); ++i)
                range.push(i)
            selected = range
        } else if (modifiers & (Qt.ControlModifier | Qt.MetaModifier)) {
            let rows = selected.slice()
            const at = rows.indexOf(row)
            if (at < 0) rows.push(row)
            else rows.splice(at, 1)
            selected = rows
            anchor = row
        } else {
            selected = [row]
            anchor = row
        }
        list.currentIndex = row
    }
    function save(values, selection) {
        form.errorText = ""
        if (!form.controller.commit(setting.key, values))
            return false
        selected = selection
        anchor = selection.length ? selection[0] : -1
        return true
    }
    function removeSelection() {
        if (selected.length)
            save(paths.filter((path, index) => !selected.includes(index)), [])
    }
    function moveBy(step) {
        if (!selected.length)
            return
        const ordered = paths.map((path, index) => ({path, index}))
        const selectedOrder = selected.slice().sort((a,b) => step < 0 ? a-b : b-a)
        for (const row of selectedOrder) {
            const at = ordered.findIndex(item => item.index === row)
            const next = at + step
            if (next >= 0 && next < ordered.length && !selected.includes(ordered[next].index))
                [ordered[at], ordered[next]] = [ordered[next], ordered[at]]
        }
        if (ordered.every((item, index) => item.index === index))
            return
        save(ordered.map(item => item.path), ordered.map((item,i) => selected.includes(item.index) ? i : -1).filter(i => i >= 0))
    }
    function updateDrop(scenePosition) {
        if (dragRow < 0)
            return
        const position = list.contentItem.mapFromItem(null, scenePosition)
        const index = list.indexAt(position.x, position.y)
        dropRow = index >= 0 ? index : (position.y < 0 ? 0 : list.count - 1)
    }
    function finishDrag(confirm) {
        const row = dragRow
        const target = dropRow
        dragRow = -1
        dropRow = -1
        if (form.activePathList === control && editing < 0)
            form.activePathList = null
        if (!confirm || row < 0 || target < 0 || target === row)
            return
        let values = paths.slice()
        values.splice(target, 0, values.splice(row, 1)[0])
        save(values, [target])
    }
    function edit(row) {
        draft = row < paths.length ? paths[row] : ""
        form.activePathList = control
        editing = row
        list.currentIndex = row
        list.positionViewAtIndex(row, ListView.Contain)
    }
    function finishEdit(confirm, returnToList) {
        const row = editing
        const value = draft
        if (row < 0)
            return
        editing = -1
        if (form.activePathList === control)
            form.activePathList = null
        if (returnToList)
            list.forceActiveFocus()
        if (confirm && (row < paths.length || value)) {
            let values = paths.slice()
            if (value)
                values[row] = value
            else
                values.splice(row, 1)
            save(values, value ? [row] : [])
        }
    }
    function dismissTransient(): bool {
        if (editing >= 0) {
            const editor = list.itemAtIndex(editing)?.editor
            if (!editor?.editContext?.close())
                finishEdit(false, true)
            return true
        }
        if (dragRow >= 0) {
            finishDrag(false)
            return true
        }
        return false
    }

    Rectangle {
        width: Math.max(0, control.width - buttons.width - 10)
        height: parent.height
        radius: 6
        color: control.form.colors["control.fill.default"]
        ListView {
            id: list
            readonly property bool settingsTabStop: true
            objectName: control.setting.name + "List"
            anchors.fill: parent
            anchors.margins: 4
            anchors.rightMargin: 4 + verticalBar.gutter
            anchors.bottomMargin: 4 + horizontalBar.gutter
            contentWidth: Math.max(width, control.widestPath)
            clip: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.AutoFlickIfNeeded
            model: control.paths.length + (control.editing === control.paths.length ? 1 : 0)
            Accessible.role: Accessible.List
            Accessible.name: control.setting.label
            Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                id: verticalBar
                viewport: list
                colors: control.form.colors
                needed: list.contentHeight > list.parent.height - 8
                        - (control.widestPath > list.parent.width - 8 ? horizontalBar.extent : 0)
            }
            Basic.ScrollBar.horizontal: Ui.ScrollAreaBar {
                id: horizontalBar
                viewport: list
                colors: control.form.colors
                needed: control.widestPath > list.width
            }
            Keys.onDeletePressed: control.removeSelection()
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_F2 && currentIndex >= 0) {
                    control.edit(currentIndex)
                    event.accepted = true
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                    const row = Math.max(0, Math.min(count - 1, currentIndex + (event.key === Qt.Key_Down ? 1 : -1)))
                    if (row >= 0 && row < count)
                        control.select(row, event.modifiers)
                    event.accepted = true
                }
            }
            TapHandler {
                id: blankTap
                acceptedButtons: Qt.LeftButton
                function isEmptyAt(point) {
                    const position = list.contentItem.mapFromItem(null, point.scenePosition)
                    return list.indexAt(position.x, position.y) < 0
                }
                onTapped: point => {
                    if (control.editing < 0 && isEmptyAt(point) &&
                        !(blankTap.point.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier))) {
                        control.selected = []
                        control.anchor = -1
                    }
                }
                onDoubleTapped: function(point) {
                    if (isEmptyAt(point))
                        control.edit(control.paths.length)
                }
            }
            delegate: Rectangle {
                id: row
                required property int index
                objectName: control.setting.name + "Row" + index
                width: list.contentWidth
                height: Math.max(28, text.implicitHeight + 8)
                readonly property bool selected: control.selected.includes(index)
                readonly property alias editor: editorLoader.item
                color: "transparent"
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: 6
                    color: row.selected ? control.form.colors["selection.fill"] : rowHover.hovered ? control.form.colors["control.fill.hover"] : "transparent"
                }
                HoverHandler { id: rowHover }
                Accessible.role: Accessible.ListItem
                Accessible.name: control.paths[index] || ""
                Accessible.selected: selected
                Text {
                    id: text
                    visible: control.editing !== row.index
                    x: grip.width + 11
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 6
                    text: control.paths[row.index] || ""
                    clip: true
                    color: control.form.colors[row.selected ? "text.accent" : "text.primary"]
                    font: control.form.panel.controlFont
                    renderType: Text.NativeRendering
                }
                Rectangle {
                    objectName: control.setting.name + "DropIndicator" + row.index
                    visible: control.dragRow >= 0 && control.dropRow === row.index
                    width: parent.width
                    height: 2
                    y: control.dragRow < row.index ? parent.height - 2 : 0
                    color: control.form.colors["accent.default"]
                }
                TapHandler {
                    id: tap
                    enabled: control.editing !== row.index
                    onTapped: {
                        list.forceActiveFocus(Qt.MouseFocusReason)
                        control.select(row.index, tap.point.modifiers)
                    }
                    onDoubleTapped: control.edit(row.index)
                }
                Item {
                    id: grip
                    objectName: control.setting.name + "Grip" + row.index
                    width: 28
                    height: parent.height
                    Image {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        source: "image://editor-icons/re_order_dots_vertical_16_regular/16/" +
                                control.form.colors[row.selected ? "text.accent" : "text.primary"].toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg"
                        Accessible.ignored: true
                    }
                    DragHandler {
                        id: drag
                        enabled: control.editing < 0
                        target: null
                        grabPermissions: PointerHandler.CanTakeOverFromItems
                        onGrabChanged: (transition, point) => {
                            if (transition === PointerDevice.GrabExclusive) {
                                list.cancelFlick()
                                control.form.activePathList = control
                                control.dragRow = row.index
                                control.updateDrop(point.scenePosition)
                            } else if (transition === PointerDevice.UngrabExclusive) {
                                control.updateDrop(point.scenePosition)
                                control.finishDrag(true)
                            } else if (transition === PointerDevice.CancelGrabExclusive) {
                                control.finishDrag(false)
                            }
                        }
                        onTranslationChanged: if (active) control.updateDrop(centroid.scenePosition)
                    }
                }
                Loader {
                    id: editorLoader
                    anchors.left: grip.right
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    active: control.editing === row.index
                    sourceComponent: SettingsLineEdit {
                        id: pathEdit
                        objectName: control.setting.name + "Edit"
                        text: control.draft
                        form: control.form
                        onTextEdited: control.draft = pathEdit.text
                        onAccepted: control.finishEdit(true, true)
                        Keys.onEscapePressed: control.finishEdit(false, true)
                        function commitOnFocusLoss() {
                            if (control.editing === row.index)
                                control.finishEdit(true, false)
                        }
                        onActiveFocusChanged: if (!activeFocus && !editContext.ownsFocus()) commitOnFocusLoss()
                        Connections {
                            target: pathEdit.editContext
                            function onFocusLost() { pathEdit.commitOnFocusLoss() }
                        }
                        Component.onCompleted: Qt.callLater(function() {
                            if (control.editing === row.index) {
                                pathEdit.forceActiveFocus()
                                pathEdit.selectAll()
                            }
                        })
                    }
                }
            }
        }
        DropArea {
            anchors.fill: parent
            onEntered: drag => drag.accepted = (drag.supportedActions & Qt.CopyAction) && control.form.controller.droppedPaths(control.setting.key, drag.urls).length > 0
            onDropped: function(drop) {
                const paths = control.form.controller.droppedPaths(control.setting.key, drop.urls)
                if ((drop.supportedActions & Qt.CopyAction) && paths.length) {
                    control.save(control.paths.concat(paths), [])
                    drop.accept(Qt.CopyAction)
                }
            }
        }
    }
    Column {
        id: buttons
        anchors.right: parent.right
        width: 100
        spacing: 10
        SettingsButton { objectName: control.setting.name + "Add"; width: parent.width; form: control.form; text: qsTr("&Add"); onClicked: control.form.controller.browse(control.setting.key) }
        SettingsButton { objectName: control.setting.name + "Remove"; width: parent.width; form: control.form; text: qsTr("&Delete"); onClicked: control.removeSelection() }
        SettingsButton { objectName: control.setting.name + "Up"; width: parent.width; form: control.form; text: qsTr("Move &Up"); onClicked: control.moveBy(-1) }
        SettingsButton { objectName: control.setting.name + "Down"; width: parent.width; form: control.form; text: qsTr("Move D&own"); onClicked: control.moveBy(1) }
    }
}
