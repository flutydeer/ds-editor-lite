pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: control
    required property Item form
    required property var setting
    objectName: setting.name
    implicitWidth: setting.width || 366
    implicitHeight: 192
    readonly property var paths: form.settingValues[setting.key] || []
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
        save(ordered.map(item => item.path), ordered.map((item,i) => selected.includes(item.index) ? i : -1).filter(i => i >= 0))
    }
    function finishDrag() {
        const row = dragRow
        const target = dropRow
        dragRow = -1
        dropRow = -1
        if (row < 0 || target < 0 || target === row)
            return
        let values = paths.slice()
        values.splice(target, 0, values.splice(row, 1)[0])
        save(values, [target])
    }
    function edit(row) {
        editing = row
        draft = row < paths.length ? paths[row] : ""
        list.currentIndex = row
        list.positionViewAtIndex(row, ListView.Contain)
    }
    function finishEdit(confirm) {
        const row = editing
        const value = draft
        if (row < 0)
            return
        editing = -1
        if (confirm && (row < paths.length || value)) {
            let values = paths.slice()
            if (value)
                values[row] = value
            else
                values.splice(row, 1)
            save(values, value ? [row] : [])
        }
        list.forceActiveFocus()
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
            clip: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            model: control.paths.length + (control.editing === control.paths.length ? 1 : 0)
            Accessible.role: Accessible.List
            Accessible.name: control.setting.label
            Basic.ScrollBar.vertical: Basic.ScrollBar {}
            Keys.onDeletePressed: control.removeSelection()
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_F2 && currentIndex >= 0) {
                    control.edit(currentIndex)
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    control.dragRow = -1
                    control.dropRow = -1
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                    const row = Math.max(0, Math.min(count - 1, currentIndex + (event.key === Qt.Key_Down ? 1 : -1)))
                    if (row >= 0 && row < count)
                        control.select(row, event.modifiers)
                    event.accepted = true
                }
            }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onDoubleTapped: function(point) {
                    if (list.indexAt(point.position.x, point.position.y + list.contentY) < 0)
                        control.edit(control.paths.length)
                }
            }
            delegate: Rectangle {
                id: row
                required property int index
                objectName: control.setting.name + "Row" + index
                width: list.width
                height: Math.max(26, text.implicitHeight + 8)
                readonly property bool selected: control.selected.includes(index)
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
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 6
                    text: control.paths[row.index] || ""
                    elide: Text.ElideMiddle
                    color: control.form.colors[row.selected ? "text.accent" : "text.primary"]
                    font: control.form.panel.controlFont
                    renderType: Text.NativeRendering
                }
                Rectangle {
                    visible: control.dragRow >= 0 && control.dropRow === row.index
                    width: parent.width
                    height: 2
                    y: control.dragRow < row.index ? parent.height - 2 : 0
                    color: control.form.colors["accent.default"]
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: control.editing !== row.index
                    onClicked: mouse => {
                        list.forceActiveFocus(Qt.MouseFocusReason)
                        control.select(row.index, mouse.modifiers)
                    }
                    onDoubleClicked: control.edit(row.index)
                }
                Item {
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
                        target: null
                        onActiveChanged: {
                            if (active) {
                                control.dragRow = row.index
                                control.dropRow = row.index
                            } else {
                                control.finishDrag()
                            }
                        }
                        onCentroidChanged: {
                            if (!active)
                                return
                            const pos = parent.mapToItem(list.contentItem, centroid.position)
                            const index = list.indexAt(pos.x, pos.y)
                            control.dropRow = index >= 0 ? index : (pos.y < 0 ? 0 : list.count - 1)
                        }
                        onCanceled: { control.dragRow = -1; control.dropRow = -1 }
                    }
                }
                Loader {
                    anchors.fill: parent
                    active: control.editing === row.index
                    sourceComponent: Basic.TextField {
                        id: pathEdit
                        objectName: control.setting.name + "Edit"
                        text: control.draft
                        selectByMouse: true
                        font: control.form.panel.controlFont
                        onTextEdited: control.draft = pathEdit.text
                        onAccepted: control.finishEdit(true)
                        Keys.onEscapePressed: control.finishEdit(false)
                        onActiveFocusChanged: if (!activeFocus && control.editing === row.index) control.finishEdit(true)
                        Component.onCompleted: { forceActiveFocus(); selectAll() }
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
        spacing: 6
        SettingsButton { objectName: control.setting.name + "Add"; width: parent.width; form: control.form; text: qsTranslate("PathEditor", "&Add"); onClicked: control.form.controller.browse(control.setting.key) }
        SettingsButton { objectName: control.setting.name + "Remove"; width: parent.width; form: control.form; text: qsTranslate("PathEditor", "&Delete"); onClicked: control.removeSelection() }
        SettingsButton { objectName: control.setting.name + "Up"; width: parent.width; form: control.form; text: qsTranslate("PathEditor", "Move &Up"); onClicked: control.moveBy(-1) }
        SettingsButton { objectName: control.setting.name + "Down"; width: parent.width; form: control.form; text: qsTranslate("PathEditor", "Move D&own"); onClicked: control.moveBy(1) }
    }
}
