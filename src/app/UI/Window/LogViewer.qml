pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQml.Models

Rectangle {
    id: viewer
    required property var messages
    required property ItemSelectionModel selection
    required property font controlFont
    required property font logFont
    required property int windowMargin
    required property int spacing
    required property int rowExtent
    required property int rowTextTop
    required property var colors
    property var levelNames: []
    property var tagNames: []
    property string searchLabel
    property string clearLabel
    property string autoScrollLabel
    property string copyLabel
    property string copyMessageLabel
    property string selectedTag
    color: colors["surface.window"]
    signal levelRequested(int index)
    signal tagRequested(string tag)
    signal searchRequested(string text)
    signal clearRequested()
    signal copyRequested(bool messageOnly)
    signal rowPicked(int row, int modifiers)
    signal allRowsRequested()

    FocusDismissal {}
    function updateScrollPosition() { Qt.callLater(table.updateScrollPosition) }
    FontMetrics { id: normalMetrics; font: viewer.controlFont }

    RowLayout {
        id: toolbar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: viewer.windowMargin
        spacing: viewer.spacing
        ThemedChoice {
            id: level
            objectName: "logLevel"
            originRoot: viewer
            colors: viewer.colors
            underlyingColor: viewer.color
            font: viewer.controlFont
            model: viewer.levelNames
            showIndicator: false
            Layout.preferredWidth: Math.ceil(viewer.levelNames.reduce(
                (width, name) => Math.max(width, normalMetrics.advanceWidth(name)), 0)) + 46
            Accessible.name: viewer.levelNames[currentIndex] ?? ""
            onActivated: (index) => viewer.levelRequested(index)
        }
        ThemedChoice {
            id: tag
            objectName: "logTag"
            originRoot: viewer
            colors: viewer.colors
            underlyingColor: viewer.color
            font: viewer.controlFont
            model: viewer.tagNames
            showIndicator: false
            currentIndex: viewer.selectedTag ? Math.max(0, viewer.tagNames.indexOf(viewer.selectedTag)) : 0
            Layout.preferredWidth: Math.max(160, Math.ceil(viewer.tagNames.reduce(
                (width, name) => Math.max(width, normalMetrics.advanceWidth(name)), 0)) + 46)
            Accessible.name: currentText
            onActivated: (index) => {
                viewer.selectedTag = index > 0 ? viewer.tagNames[index] : ""
                viewer.tagRequested(viewer.selectedTag)
            }
        }
        ThemedTextField {
            id: search
            objectName: "logSearch"
            focus: Qt.styleHints.tabFocusBehavior !== Qt.TabFocusAllControls
                   && (Qt.styleHints.tabFocusBehavior & Qt.TabFocusTextControls) !== 0
            colors: viewer.colors
            originRoot: viewer
            underlyingColor: viewer.color
            font: viewer.controlFont
            Layout.fillWidth: true
            Layout.minimumWidth: 30
            placeholderText: viewer.searchLabel
            Accessible.name: viewer.searchLabel
            rightPadding: text.length ? 27 : 9
            onTextChanged: viewer.searchRequested(text)
            Basic.ToolButton {
                visible: search.text.length > 0
                width: 24
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: "\u00d7"
                Accessible.name: viewer.clearLabel
                onClicked: { search.clear(); search.forceActiveFocus() }
                contentItem: Text {
                    text: parent.text
                    color: viewer.colors["text.secondary"]
                    horizontalAlignment: Text.AlignHCenter
                }
                background: Item {}
            }
        }
        Basic.CheckBox {
            id: follow
            objectName: "logFollow"
            checked: true
            font: viewer.controlFont
            text: viewer.autoScrollLabel
            padding: 0
            spacing: 6
            implicitWidth: 16 + spacing + followText.implicitWidth
            implicitHeight: 28
            hoverEnabled: true
            onToggled: viewer.updateScrollPosition()
            indicator: Item {
                width: 16
                height: 16
                y: Math.floor((follow.height - height - 1) / 2)
                ScreenControlShape {
                    anchors.fill: parent
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                    radius: 4
                    fill: viewer.colors[follow.checked
                        ? (follow.down ? "control.fill.checkedPressed" :
                           follow.hovered ? "control.fill.checkedHover" : "control.fill.checked")
                        : (follow.down ? "checkBox.fill.uncheckedPressed" :
                           follow.hovered ? "checkBox.fill.uncheckedHover" : "checkBox.fill.unchecked")]
                }
                Image {
                    anchors.fill: parent
                    source: "qrc:/svg/checkbox/check-line-padded.svg"
                    visible: follow.checked
                }
            }
            contentItem: Item {
                ScreenLabel {
                    id: followText
                    x: 16 + follow.spacing
                    y: -1 / Screen.devicePixelRatio
                    width: parent.width - x
                    height: parent.height
                    text: follow.text
                    font: follow.font
                    color: viewer.colors["control.foreground.default"]
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                    backgroundColor: viewer.color
                }
            }
        }
        ThemedTextButton {
            objectName: "logClear"
            text: viewer.clearLabel
            font: viewer.controlFont
            colors: viewer.colors
            originRoot: viewer
            underlyingColor: viewer.color
            onClicked: viewer.clearRequested()
        }
    }

    Item {
        id: tableFrame
        readonly property color color: viewer.colors["surface.sunken"]
        anchors.top: toolbar.bottom
        anchors.topMargin: viewer.spacing
        anchors.left: toolbar.left
        anchors.right: toolbar.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: viewer.windowMargin
        ScreenControlShape {
            anchors.fill: parent
            radius: 4
            fill: tableFrame.color
            stroke: viewer.colors["border.default"]
            originRoot: viewer
            rootOrigin: Qt.point(0, 0)
        }

        Basic.HorizontalHeaderView {
            id: header
            anchors.top: parent.top
            anchors.topMargin: 5
            anchors.left: table.left
            width: table.width
            height: viewer.rowExtent
            syncView: table
            resizableColumns: true
            clip: true
            delegate: Item {
                required property string display
                implicitWidth: 48
                implicitHeight: header.height
                ScreenLabel {
                    anchors.fill: parent
                    text: parent.display
                    font: viewer.logFont
                    color: viewer.colors["text.primary"]
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                    backgroundColor: tableFrame.color
                }
            }
        }
        TableView {
            id: table
            objectName: "logTableView"
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 5
            anchors.rightMargin: 5
            anchors.bottomMargin: 5
            clip: true
            model: viewer.messages
            selectionModel: viewer.selection
            selectionBehavior: TableView.SelectRows
            selectionMode: TableView.ExtendedSelection
            editTriggers: TableView.NoEditTriggers
            pointerNavigationEnabled: false
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            animate: false
            // Rows have a fixed height even while the filtered window is hidden.
            contentHeight: rows * viewer.rowExtent
            columnWidthProvider: function(column) {
                const explicit = explicitColumnWidth(column)
                if (explicit >= 0)
                    return explicit
                if (column < 3)
                    return [100, 48, 180][column]
                return Math.max(32, width - columnWidthProvider(0)
                                          - columnWidthProvider(1) - columnWidthProvider(2))
            }
            rowHeightProvider: (row) => viewer.rowExtent
            onWidthChanged: Qt.callLater(forceLayout)
            onContentHeightChanged: viewer.updateScrollPosition()
            onHeightChanged: viewer.updateScrollPosition()
            onLayoutChanged: {
                if (scroll.travel === 0)
                    Qt.callLater(alignShortTable)
            }
            onMovementEnded: follow.checked = atYEnd
            function rowOffset() {
                if (topRow < 0 || leftColumn < 0)
                    return 0
                // Filtering can move the loaded rows within the Flickable's content item.
                const first = itemAtCell(Qt.point(leftColumn, topRow))
                return first ? topRow * viewer.rowExtent + contentY - first.y : 0
            }
            function scrollToOffset(offset) {
                if (!rows || !scroll.travel)
                    return
                const position = Math.max(0, Math.min(offset, scroll.travel))
                const row = Math.floor(position / viewer.rowExtent)
                positionViewAtRow(row, TableView.AlignTop, position - row * viewer.rowExtent)
            }
            function updateScrollPosition() {
                if (!rows)
                    return
                if (!scroll.travel)
                    alignShortTable()
                else if (follow.checked)
                    positionViewAtRow(rows - 1, TableView.AlignBottom)
                else if (rowOffset() > scroll.travel)
                    scrollToOffset(scroll.travel)
            }
            function alignShortTable() {
                if (!rows || scroll.travel)
                    return
                // Filtering and showing a hidden window can rebuild delegates after the
                // row count changes. Align using the new first delegate's actual position.
                const first = itemAtCell(Qt.point(Math.max(0, leftColumn), 0))
                if (first)
                    contentY = first.y
                else if (topRow >= 0)
                    positionViewAtRow(0, TableView.AlignTop)
                else
                    contentY = originY
            }
            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                    const unit = viewer.rowExtent * Qt.styleHints.wheelScrollLines / 120
                    const delta = event.pixelDelta.x || event.pixelDelta.y ? event.pixelDelta
                        : Qt.point(event.angleDelta.x * unit, event.angleDelta.y * unit)
                    const shifted = event.modifiers & Qt.ShiftModifier
                    const dx = delta.x || (shifted ? delta.y : 0)
                    if (dx) {
                        const maximum = table.originX + Math.max(0, table.contentWidth - table.width)
                        table.contentX = Math.max(table.originX, Math.min(maximum, table.contentX - dx))
                    }
                    if (delta.y && !shifted) {
                        const offset = table.rowOffset() - delta.y
                        follow.checked = offset >= scroll.travel
                        table.scrollToOffset(offset)
                    }
                    event.accepted = true
                }
            }
            Keys.onPressed: (event) => {
                if (event.matches(StandardKey.SelectAll)) {
                    viewer.allRowsRequested()
                    event.accepted = true
                    return
                }
                const page = Math.max(1, Math.floor(height / viewer.rowExtent))
                let next = currentRow
                switch (event.key) {
                    case Qt.Key_Up: --next; break
                    case Qt.Key_Down: ++next; break
                    case Qt.Key_PageUp: next -= page; break
                    case Qt.Key_PageDown: next += page; break
                    case Qt.Key_Home: next = 0; break
                    case Qt.Key_End: next = rows - 1; break
                    default: return
                }
                if (rows) {
                    next = Math.max(0, Math.min(next, rows - 1))
                    if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.ShiftModifier))
                        viewer.selection.setCurrentIndex(index(next, 0), ItemSelectionModel.NoUpdate)
                    else
                        viewer.rowPicked(next, event.modifiers)
                    if (scroll.travel > 0)
                        positionViewAtRow(next, TableView.Contain)
                    Qt.callLater(() => follow.checked = atYEnd)
                }
                event.accepted = true
            }
            delegate: Rectangle {
                id: cell
                required property int row
                required property string display
                required property bool selected
                required property color levelColor
                color: selected ? viewer.colors["selection.inactiveFill"] : tableFrame.color
                implicitWidth: 100
                implicitHeight: viewer.rowExtent
                clip: true
                Accessible.role: Accessible.Cell
                Accessible.name: display
                Accessible.selected: selected
                Accessible.onPressAction: viewer.rowPicked(row, Qt.NoModifier)
                ScreenLabel {
                    anchors.fill: parent
                    anchors.leftMargin: 3
                    anchors.rightMargin: 3
                    anchors.topMargin: viewer.rowTextTop
                    text: cell.display
                    font: viewer.logFont
                    color: cell.levelColor
                    verticalAlignment: Qt.AlignTop
                    elide: Qt.ElideRight
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                    backgroundColor: Qt.tint(tableFrame.color, cell.color)
                }
                TapHandler {
                    onTapped: {
                        table.forceActiveFocus(Qt.MouseFocusReason)
                        viewer.rowPicked(cell.row, point.modifiers)
                    }
                }
            }
            Basic.ScrollBar.horizontal: Basic.ScrollBar {
                id: horizontal
                parent: tableFrame
                anchors.left: table.left
                anchors.right: table.right
                anchors.rightMargin: scroll.visible ? scroll.width : 0
                anchors.bottom: table.bottom
                visible: size < 1
            }
            Controls.ContextMenu.menu: viewer.selection.hasSelection ? copyMenu : null
        }
        Basic.ScrollBar {
            id: scroll
            orientation: Qt.Vertical
            width: 16
            padding: 0
            hoverEnabled: true
            anchors.top: table.top
            anchors.right: table.right
            anchors.bottom: table.bottom
            anchors.bottomMargin: horizontal.visible ? horizontal.height : 0
            visible: table.contentHeight > table.height
            readonly property real travel: Math.max(0, table.contentHeight - table.height)
            size: Math.min(1, Math.max(1, Math.floor(table.height / viewer.rowExtent)) / Math.max(1, table.rows))
            position: travel > 0 ? Math.max(0, Math.min(1, table.rowOffset() / travel)) * (1 - size) : 0
            onPositionChanged: {
                if (pressed && size < 1) {
                    table.scrollToOffset(travel * position / (1 - size))
                    follow.checked = position + size >= 0.9999
                }
            }
            contentItem: Item {
                ScreenControlShape {
                    readonly property real margin: scroll.hovered || scroll.pressed ? 5 : 6
                    x: margin
                    y: Math.round(parent.y) - parent.y + margin
                    width: Math.max(0, parent.width - 2 * margin)
                    height: Math.max(0, Math.floor(parent.height) - 2 * margin)
                    radius: scroll.hovered || scroll.pressed ? 3 : 2
                    fill: viewer.colors[scroll.pressed ? "scrollbar.handlePressed" :
                                        scroll.hovered ? "scrollbar.handleHover" : "scrollbar.handle"]
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                }
            }
            background: Item {}
        }
        Basic.SelectionRectangle { target: table }
    }

    Shortcut {
        sequences: [StandardKey.Copy]
        enabled: !search.activeFocus && viewer.selection.hasSelection
        onActivated: viewer.copyRequested(false)
    }
    Basic.Menu {
        id: copyMenu
        objectName: "logContextMenu"
        popupType: Basic.Popup.Item
        Basic.MenuItem {
            text: viewer.copyLabel
            onTriggered: viewer.copyRequested(false)
        }
        Basic.MenuItem {
            objectName: "copyLogMessages"
            text: viewer.copyMessageLabel
            onTriggered: viewer.copyRequested(true)
        }
    }
}
