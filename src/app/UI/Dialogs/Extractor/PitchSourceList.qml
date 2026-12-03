pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: form
    implicitWidth: 256
    implicitHeight: 192
    required property var controller
    required property list<string> labels
    required property font controlFont
    readonly property var colors: controller.dialogColors
    readonly property int rowHeight: Math.ceil(metrics.height) + 8
    readonly property int longest: Math.ceil(labels.reduce(
        (width, label) => Math.max(width, metrics.advanceWidth(label)), 0)) + 22
    readonly property int barSize: 16
    readonly property bool needsVertical: labels.length * rowHeight >
        height - (longest > width ? barSize : 0)
    readonly property bool needsHorizontal: longest > width - (needsVertical ? barSize : 0)
    FontMetrics { id: metrics; font: form.controlFont }

    component Bar: Basic.ScrollBar {
        id: bar
        padding: 6
        policy: Basic.ScrollBar.AlwaysOn
        hoverEnabled: true
        background: null
        contentItem: Rectangle {
            implicitWidth: 4
            implicitHeight: 4
            radius: 2
            color: form.colors[bar.hovered || bar.pressed ? "scrollbar.handleHover" : "scrollbar.handle"]
        }
    }
    ListView {
        id: sources
        objectName: "pitchSourceList"
        width: form.width - (vertical.visible ? vertical.width : 0)
        height: form.height - (horizontal.visible ? horizontal.height : 0)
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
        Keys.onHomePressed: select(0)
        Keys.onEndPressed: select(count - 1)
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp) {
                const page = Math.max(1, Math.floor(height / form.rowHeight))
                select(Math.max(0, Math.min(count - 1,
                    currentIndex + (event.key === Qt.Key_PageDown ? page : -page))))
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
            readonly property color backgroundColor: selected ? form.colors["selection.inactiveFill"]
                : hover.hovered ? form.colors["control.fill.default"] : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData
            Accessible.selected: selected
            Accessible.onPressAction: sources.select(index)
            Rectangle { anchors.fill: parent; radius: 6; color: row.backgroundColor }
            ScreenLabel {
                x: 11
                width: parent.width - 22
                height: parent.height
                text: row.modelData
                elide: Qt.ElideNone
                font: form.controlFont
                color: form.colors["text.primary"]
                backgroundColor: Qt.tint(form.colors["surface.input"], row.backgroundColor)
                originRoot: form
                rootOrigin: Qt.point(0, 0)
            }
            HoverHandler { id: hover }
            TapHandler { onTapped: sources.select(row.index) }
        }
        Basic.ScrollBar.vertical: Bar {
            id: vertical
            parent: form
            x: sources.width
            height: sources.height
            width: form.barSize
            visible: form.needsVertical
        }
        Basic.ScrollBar.horizontal: Bar {
            id: horizontal
            parent: form
            y: sources.height
            width: sources.width
            height: form.barSize
            visible: form.needsHorizontal
        }
    }
}
