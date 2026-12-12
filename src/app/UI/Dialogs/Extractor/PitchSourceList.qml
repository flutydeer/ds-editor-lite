pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: form
    focus: true
    implicitWidth: 256
    implicitHeight: 192
    required property var controller
    required property list<string> labels
    Component.onCompleted: controller.setContentMinimum(0, rowHeight)
    Connections {
        target: form.controller
        function onRejected() { sources.currentIndex = -1 }
    }
    readonly property font controlFont: ScreenControlStyle.controlFont
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    property alias currentIndex: sources.currentIndex
    readonly property int rowHeight: Math.ceil(metrics.height) + 8
    readonly property int longest: Math.ceil(labels.reduce(
        (width, label) => Math.max(width, metrics.advanceWidth(label)), 0)) + 22
    readonly property bool needsVertical: labels.length * rowHeight >
        height - (longest > width ? horizontal.extent : 0)
    FontMetrics { id: metrics; font: form.controlFont }

    ListView {
        id: sources
        objectName: "pitchSourceList"
        width: Math.max(0, form.width - vertical.gutter)
        height: Math.max(0, form.height - horizontal.gutter)
        clip: true
        focus: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        model: form.labels
        contentWidth: Math.max(width, form.longest)
        currentIndex: -1
        keyNavigationEnabled: true
        onCurrentIndexChanged: form.controller.selectSource(currentIndex)
        Accessible.role: Accessible.List
        Accessible.name: qsTranslate("ExtractPitchParamDialog", "Select an audio clip")
        function select(row: int) {
            if (row >= 0 && row < count) {
                currentIndex = row
                positionViewAtIndex(row, ListView.Contain)
                forceActiveFocus()
            }
        }
        property string searchPrefix: ""
        Timer {
            id: searchTimeout
            interval: Qt.styleHints.keyboardInputInterval
            onTriggered: sources.searchPrefix = ""
        }
        function search(text: string) {
            const repeated = searchPrefix.length === 1 && searchPrefix === text
            const start = currentIndex + (searchPrefix.length && !repeated ? 0 : 1)
            searchPrefix = repeated ? text : searchPrefix + text
            searchTimeout.restart()
            for (let i = 0; i < count; ++i) {
                const row = (Math.max(0, start) + i) % count
                if (form.labels[row].toLocaleLowerCase().startsWith(searchPrefix)) {
                    select(row)
                    break
                }
            }
        }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                form.controller.reject()
                event.accepted = true
            } else if ((event.key === Qt.Key_Enter || event.key === Qt.Key_Return) && currentIndex >= 0) {
                form.controller.accept()
                event.accepted = true
            } else if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                select(event.key === Qt.Key_Home ? 0 : count - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp) {
                const page = Math.max(1, Math.floor(height / form.rowHeight))
                select(Math.max(0, Math.min(count - 1,
                    currentIndex + (event.key === Qt.Key_PageDown ? page : -page))))
                event.accepted = true
            } else if (!(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                       && event.text.length && event.text.charCodeAt(0) >= 32) {
                search(event.text.toLocaleLowerCase())
                event.accepted = true
            }
        }
        delegate: Item {
            id: row
            required property string modelData
            required property int index
            width: sources.contentWidth
            height: form.rowHeight
            readonly property bool selected: ListView.isCurrentItem
            readonly property color backgroundColor: selected ? Theme.selectionInactiveFill
                : hover.hovered ? Theme.controlFillDefault : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData
            Accessible.selected: selected
            Accessible.onPressAction: sources.select(index)
            Rectangle { anchors.fill: parent; radius: 6; color: row.backgroundColor }
            ScreenLabel {
                x: 11
                y: 1 / Screen.devicePixelRatio
                width: parent.width - 22
                height: parent.height
                text: row.modelData
                elide: Qt.ElideNone
                font: form.controlFont
                color: Theme.textPrimary
                backgroundColor: Qt.tint(Theme.surfaceWindow, row.backgroundColor)
                originRoot: form
                rootOrigin: form.rootOrigin
            }
            HoverHandler { id: hover }
            TapHandler { onTapped: sources.select(row.index) }
        }
        Basic.ScrollBar.vertical: ScrollAreaBar {
            id: vertical
            viewport: sources
            needed: form.needsVertical
        }
        Basic.ScrollBar.horizontal: ScrollAreaBar {
            id: horizontal
            viewport: sources
            needed: form.longest > sources.width
        }
    }
}
