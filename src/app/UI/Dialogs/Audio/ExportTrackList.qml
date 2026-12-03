pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import ".."
import "../ScreenGeometry.js" as Geometry

ListView {
    id: list
    required property Item form
    objectName: "audioExportTracks"
    width: parent.width
    implicitWidth: 180
    implicitHeight: 192
    clip: true
    enabled: form.dataValues.source === 2
    model: form.editor.trackNames
    keyNavigationEnabled: true
    activeFocusOnTab: enabled
    boundsBehavior: Flickable.StopAtBounds
    property int selectionAnchor: -1
    readonly property var appearance: {
        const colors = form.colors
        return form.editor.trackAppearance(Screen.devicePixelRatio)
    }
    function selectRow(row, modifiers, checkbox) {
        if (!enabled || row < 0 || row >= count) return
        const selected = form.dataValues.selectedTracks
        const additive = !!(modifiers & (Qt.ControlModifier | Qt.MetaModifier))
        let next = []
        if ((modifiers & Qt.ShiftModifier) && selectionAnchor >= 0) {
            if (additive) next = selected.slice()
            for (let n = Math.min(selectionAnchor, row); n <= Math.max(selectionAnchor, row); ++n)
                if (next.indexOf(n) < 0) next.push(n)
        } else if (additive || checkbox) {
            next = selected.filter(n => n !== row)
            if (next.length === selected.length) next.push(row)
            selectionAnchor = row
        } else {
            next = [row]
            selectionAnchor = row
        }
        currentIndex = row
        form.editor.setSelectedTracks(next)
    }
    Keys.onPressed: event => {
        if (event.matches(StandardKey.SelectAll)) {
            form.editor.setSelectedTracks(Array.from({length: count}, (_, i) => i))
        } else if (event.key === Qt.Key_Space) {
            selectRow(currentIndex, event.modifiers, true)
        } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
            selectRow(Math.max(0, Math.min(count - 1, currentIndex + (event.key === Qt.Key_Up ? -1 : 1))),
                      event.modifiers, false)
            positionViewAtIndex(currentIndex, ListView.Contain)
        } else { return }
        event.accepted = true
    }
    delegate: Item {
        id: row
        required property int index
        required property string modelData
        readonly property bool selected: list.form.dataValues.selectedTracks.indexOf(index) >= 0
        objectName: "audioExportTrack-" + index
        width: list.width
        height: list.appearance.height
        Accessible.role: Accessible.CheckBox
        Accessible.name: modelData
        Accessible.checked: selected
        Accessible.onPressAction: list.selectRow(index, Qt.NoModifier, true)
        ScreenControlShape {
            anchors.fill: parent
            fill: row.selected ? list.form.colors["selection.inactiveFill"]
                  : hover.hovered ? list.form.colors["control.fill.default"] : "transparent"
            radius: 6
            originRoot: list.form
            rootOrigin: list.form.rootOrigin
        }
        Image {
            id: check
            readonly property rect bounds: list.appearance.check
            readonly property point position: Geometry.screenOrigin(row, list.form, list.form.rootOrigin)
            readonly property point offset: Geometry.snapOffset(Qt.point(position.x + bounds.x, position.y + bounds.y),
                                                                 list.form.rootOrigin, Screen.devicePixelRatio)
            x: bounds.x + offset.x
            y: bounds.y + offset.y
            width: Math.round(bounds.width * Screen.devicePixelRatio) / Screen.devicePixelRatio
            height: Math.round(bounds.height * Screen.devicePixelRatio) / Screen.devicePixelRatio
            source: list.appearance["image" + Number(list.enabled) + Number(row.selected)]
            smooth: false
        }
        ScreenLabel {
            id: label
            x: list.appearance.textLeft; height: row.height; width: Math.max(0, row.width - x - 8)
            text: row.modelData; font: list.form.controlFont
            color: list.form.colors["text.primary"]
            backgroundColor: Qt.tint(list.form.colors["surface.panel"],
                                     row.selected ? list.form.colors["selection.inactiveFill"] : "transparent")
            originRoot: list.form; rootOrigin: list.form.rootOrigin
        }
        HoverHandler { id: hover; enabled: list.enabled }
        MouseArea {
            anchors.fill: parent
            onClicked: mouse => {
                list.forceActiveFocus(Qt.MouseFocusReason)
                list.selectRow(row.index, mouse.modifiers, mouse.x < check.x + check.width)
            }
        }
    }
    Basic.ScrollBar.vertical: Basic.ScrollBar {}
}
