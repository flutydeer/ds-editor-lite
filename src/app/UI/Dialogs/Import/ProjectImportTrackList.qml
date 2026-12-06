pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: table
    required property var importForm
    readonly property int headerHeight: 32
    readonly property int rowHeight: Math.ceil(metrics.height) + 8
    readonly property int minimumHeight: headerHeight + rowHeight
    readonly property int preferredMinimumHeight: headerHeight + Math.max(rowHeight, importForm.choiceHeight)
    readonly property string nameHeading: importForm.midi ? qsTranslate("MidiConfigPage", "Name")
                                                   : qsTranslate("DspxConfigPage", "Name")
    readonly property string detailHeading: importForm.midi ? qsTranslate("MidiConfigPage", "Range")
                                                     : qsTranslate("DspxConfigPage", "Type")
    readonly property string countHeading: importForm.midi ? qsTranslate("MidiConfigPage", "Note Count")
                                                    : qsTranslate("DspxConfigPage", "Note Count")
    property real contentDetailWidth
    readonly property real detailWidth: Math.min(width / 2, contentDetailWidth + 15)
    readonly property real nameWidth: Math.floor((width - detailWidth) / 2)
    readonly property real countWidth: width - nameWidth - detailWidth

    FontMetrics { id: metrics; font: table.importForm.controlFont }

    function rowBackground(overlay: color): color {
        const surface = importForm.surface
        // Match the premultiplied blending of the row and its text backdrop.
        const alpha = Math.round(overlay.a * 255) / 255
        const channel = (tint, base) => (Math.round(Math.round(tint * 255) * alpha)
            + Math.round(Math.round(base * 255) * (1 - alpha))) / 255
        return Qt.rgba(channel(overlay.r, surface.r), channel(overlay.g, surface.g),
                       channel(overlay.b, surface.b), 1)
    }

    function updateWidths() {
        contentDetailWidth = importForm.controller.trackDetailWidth(importForm.controlFont, detailHeading)
    }
    Component.onCompleted: updateWidths()
    onDetailHeadingChanged: updateWidths()
    Connections {
        target: table.importForm.controller
        function onModelReset() {
            table.updateWidths()
            list.positionViewAtBeginning()
        }
    }

    component TrackLabel: ScreenLabel {
        font: table.importForm.controlFont
        originRoot: table.importForm
        rootOrigin: table.importForm.rootOrigin
        elide: Qt.ElideRight
    }

    component Heading: Rectangle {
        id: column
        required property string text
        property bool divider: true
        height: table.headerHeight
        color: hover.hovered ? Qt.tint(table.importForm.colors["surface.raised"],
                                      table.importForm.colors["control.fill.hover"])
                             : table.importForm.colors["surface.raised"]
        Accessible.role: Accessible.ColumnHeader
        Accessible.name: text
        HoverHandler { id: hover }
        TrackLabel {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 5
            text: column.text
            color: table.importForm.colors["text.primary"]
            backgroundColor: column.color
        }
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            visible: column.divider
            color: table.importForm.colors["border.subtle"]
        }
    }

    Row {
        id: headings
        height: table.headerHeight
        Heading { width: table.nameWidth; text: table.nameHeading; topLeftRadius: 4 }
        Heading { width: table.detailWidth; text: table.detailHeading }
        Heading { width: table.countWidth; text: table.countHeading; divider: false; topRightRadius: 4 }
    }

    ListView {
        id: list
        objectName: "projectImportTracks"
        anchors.top: headings.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        model: table.importForm.controller
        currentIndex: table.importForm.controller.currentTrack
        keyNavigationEnabled: false
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Accessible.role: Accessible.List
        Accessible.name: table.importForm.midi ? qsTranslate("MidiConfigPage", "Track Selector")
                                         : qsTranslate("DspxConfigPage", "Track Selector")
        property string searchPrefix

        function select(row: int) {
            if (row < 0 || row >= count)
                return
            table.importForm.controller.currentTrack = row
            positionViewAtIndex(row, ListView.Contain)
        }

        Timer {
            id: searchTimeout
            interval: Qt.styleHints.keyboardInputInterval
            onTriggered: list.searchPrefix = ""
        }

        function search(text: string) {
            const repeated = searchPrefix.length === 1 && searchPrefix === text
            const start = Math.max(0, currentIndex + (searchPrefix.length && !repeated ? 0 : 1))
            searchPrefix = repeated ? text : searchPrefix + text
            searchTimeout.restart()
            select(table.importForm.controller.findTrack(searchPrefix, start))
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Space) {
                table.importForm.controller.toggleTrack(currentIndex)
            } else if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                select(event.key === Qt.Key_Home ? 0 : count - 1)
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down
                       || event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                const page = Math.max(1, Math.floor(height / table.rowHeight))
                const step = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1
                           : event.key === Qt.Key_PageUp ? -page : page
                select(currentIndex < 0 ? 0 : Math.max(0, Math.min(count - 1, currentIndex + step)))
            } else if (!(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                       && event.text.length && event.text.charCodeAt(0) >= 32) {
                search(event.text.toLocaleLowerCase())
            } else {
                return
            }
            event.accepted = true
        }

        delegate: Rectangle {
            id: row
            required property int index
            required property string trackName
            required property string trackDetail
            required property string trackNoteCount
            required property bool trackAvailable
            required property bool trackChecked
            readonly property bool selected: index === list.currentIndex
            readonly property var colors: table.importForm.colors
            readonly property color textColor: colors[selected ? "text.accent" : "text.primary"]
            objectName: "projectImportTrack-" + index
            width: list.width
            height: table.rowHeight
            color: table.rowBackground(selected
                ? colors[hover.hovered ? "selection.hoverFill" : "selection.fill"]
                : hover.hovered ? colors["control.fill.hover"] : "transparent")
            Accessible.role: Accessible.CheckBox
            Accessible.name: trackName
            Accessible.description: trackDetail + ", " + table.countHeading + " " + trackNoteCount
            Accessible.checkable: trackAvailable
            Accessible.checked: trackChecked
            Accessible.selected: selected
            Accessible.onPressAction: {
                list.select(index)
                table.importForm.controller.toggleTrack(index)
            }

            Item {
                id: indicator
                x: 7
                y: Math.round((row.height - height) / 2)
                width: 13
                height: width
                Accessible.ignored: true
                ScreenControlShape {
                    anchors.fill: parent
                    originRoot: table.importForm
                    rootOrigin: table.importForm.rootOrigin
                    radius: 3
                    fill: row.colors[row.trackChecked ? "control.fill.checked" : "surface.input"]
                    stroke: row.trackChecked ? "transparent"
                        : row.colors[row.trackAvailable ? "border.default" : "control.border.disabled"]
                }
                ScreenPixmapIcon {
                    anchors.fill: parent
                    originRoot: table.importForm
                    rootOrigin: table.importForm.rootOrigin
                    side: 9
                    visible: row.trackChecked
                    glyph: "checkmark_16_filled"
                    tint: row.colors["text.onAccent"]
                    nativeSvg: true
                }
            }
            TrackLabel {
                x: indicator.x + indicator.width + 6
                width: Math.max(0, table.nameWidth - x - 7)
                height: row.height
                text: row.trackName
                color: row.trackAvailable ? row.textColor : row.colors["control.foreground.disabled"]
                backgroundColor: row.color
            }
            TrackLabel {
                x: table.nameWidth + 7
                width: Math.max(0, table.detailWidth - 14)
                height: row.height
                text: row.trackDetail
                color: row.textColor
                backgroundColor: row.color
            }
            TrackLabel {
                x: table.nameWidth + table.detailWidth + 7
                width: Math.max(0, table.countWidth - 14)
                height: row.height
                text: row.trackNoteCount
                color: row.textColor
                backgroundColor: row.color
            }
            HoverHandler { id: hover }
            TapHandler {
                onTapped: point => {
                    list.forceActiveFocus(Qt.MouseFocusReason)
                    list.select(row.index)
                    if (point.position.x >= indicator.x && point.position.x < indicator.x + indicator.width
                        && point.position.y >= indicator.y && point.position.y < indicator.y + indicator.height)
                        table.importForm.controller.toggleTrack(row.index)
                }
            }
        }

        Basic.ScrollBar.vertical: Basic.ScrollBar {
            id: bar
            padding: 6
            visible: size < 1
            background: null
            contentItem: Rectangle {
                implicitWidth: 4
                radius: 2
                color: table.importForm.colors[bar.hovered || bar.pressed
                                         ? "scrollbar.handleHover" : "scrollbar.handle"]
            }
        }
    }
}
