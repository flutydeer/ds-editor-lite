pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQml.Models

Rectangle {
    id: viewer
    required property QtObject controller
    required property var messages
    required property ItemSelectionModel selection
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property font logFont
    required property int windowMargin
    required property int spacing
    required property int rowExtent
    required property int rowTextTop
    readonly property var levelNames: [qsTranslate("LogWindow", "Debug"),
                                       qsTranslate("LogWindow", "Info"),
                                       qsTranslate("LogWindow", "Warning"),
                                       qsTranslate("LogWindow", "Error"),
                                       qsTranslate("LogWindow", "Fatal")]
    readonly property var tagNames: [qsTranslate("LogWindow", "All tags"),
                                     ...(messages?.sourceModel?.knownTags ?? [])]
    property string selectedTag
    color: Theme.surfaceWindow

    FocusDismissal {}
    function updateScrollPosition() { Qt.callLater(table.updateScrollPosition) }
    Connections {
        target: viewer.controller
        function onScrollRestoreRequested() { viewer.updateScrollPosition() }
    }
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
            underlyingColor: viewer.color
            font: viewer.controlFont
            model: viewer.levelNames
            showIndicator: false
            Layout.preferredWidth: Math.ceil(viewer.levelNames.reduce(
                (width, name) => Math.max(width, normalMetrics.advanceWidth(name)), 0)) + 46
            Accessible.name: viewer.levelNames[currentIndex] ?? ""
            onActivated: (index) => viewer.controller.selectLevel(index)
        }
        ThemedChoice {
            id: tag
            objectName: "logTag"
            originRoot: viewer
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
                viewer.messages.setTagFilter(viewer.selectedTag)
            }
        }
        ThemedTextField {
            id: search
            objectName: "logSearch"
            focus: Qt.styleHints.tabFocusBehavior !== Qt.TabFocusAllControls
                   && (Qt.styleHints.tabFocusBehavior & Qt.TabFocusTextControls) !== 0
            originRoot: viewer
            underlyingColor: viewer.color
            font: viewer.controlFont
            Layout.fillWidth: true
            Layout.minimumWidth: 30
            placeholderText: qsTranslate("LogWindow", "Search message or tag")
            Accessible.name: qsTranslate("LogWindow", "Search message or tag")
            rightPadding: text.length ? 27 : 9
            onTextChanged: viewer.messages.setSearchText(text)
            Basic.ToolButton {
                visible: search.text.length > 0
                width: 24
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: "\u00d7"
                Accessible.name: qsTranslate("LogWindow", "Clear")
                onClicked: { search.clear(); search.forceActiveFocus() }
                contentItem: Text {
                    text: parent.text
                    color: Theme.textSecondary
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
            text: qsTranslate("LogWindow", "Auto-scroll")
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
                    fill: follow.checked
                        ? (follow.down ? Theme.controlFillCheckedPressed :
                           follow.hovered ? Theme.controlFillCheckedHover : Theme.controlFillChecked)
                        : (follow.down ? Theme.checkBoxFillUncheckedPressed :
                           follow.hovered ? Theme.checkBoxFillUncheckedHover : Theme.checkBoxFillUnchecked)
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
                    color: Theme.controlForegroundDefault
                    originRoot: viewer
                    rootOrigin: Qt.point(0, 0)
                    backgroundColor: viewer.color
                }
            }
        }
        ThemedTextButton {
            objectName: "logClear"
            text: qsTranslate("LogWindow", "Clear")
            font: viewer.controlFont
            originRoot: viewer
            underlyingColor: viewer.color
            onClicked: viewer.messages.sourceModel.clear()
        }
    }

    Item {
        id: tableFrame
        readonly property color color: Theme.surfaceSunken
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
            stroke: Theme.borderDefault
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
                    color: Theme.textPrimary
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
            anchors.rightMargin: 5 + scroll.gutter
            anchors.bottomMargin: 5 + horizontal.gutter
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
            // TableView reads the content height during layout, before it publishes its new rows.
            contentHeight: viewer.messages.count * viewer.rowExtent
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
            onRowsChanged: viewer.updateScrollPosition()
            onHeightChanged: viewer.updateScrollPosition()
            property bool waitingForLayout: false
            onLayoutChanged: {
                if (waitingForLayout && topRow >= 0)
                    viewer.updateScrollPosition()
                else if (scroll.travel === 0)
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
                // A preloaded model can have rows before TableView has any cells to position.
                waitingForLayout = rows > 0 && topRow < 0
                if (!rows || waitingForLayout)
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
                    viewer.controller.selectAllRows()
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
                        viewer.controller.selectRow(next, event.modifiers)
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
                color: selected ? Theme.selectionInactiveFill : tableFrame.color
                implicitWidth: 100
                implicitHeight: viewer.rowExtent
                clip: true
                Accessible.role: Accessible.Cell
                Accessible.name: display
                Accessible.selected: selected
                Accessible.onPressAction: viewer.controller.selectRow(row, Qt.NoModifier)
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
                        viewer.controller.selectRow(cell.row, point.modifiers)
                    }
                }
            }
            Basic.ScrollBar.horizontal: ScrollAreaBar {
                id: horizontal
                viewport: table
                needed: table.contentWidth > table.width
            }
            Controls.ContextMenu.menu: viewer.selection.hasSelection ? copyMenu : null
        }
        ScrollAreaBar {
            id: scroll
            viewport: table
            orientation: Qt.Vertical
            headerItem: header
            needed: table.contentHeight > tableFrame.height - 10 - header.height
                    - (table.contentWidth > tableFrame.width - 10 ? horizontal.extent : 0)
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
                    fill: scroll.pressed ? Theme.scrollbarHandlePressed :
                                        scroll.hovered ? Theme.scrollbarHandleHover : Theme.scrollbarHandle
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
        onActivated: viewer.controller.copySelection(false)
    }
    Basic.Menu {
        id: copyMenu
        objectName: "logContextMenu"
        popupType: Basic.Popup.Item
        Basic.MenuItem {
            text: qsTranslate("LogWindow", "Copy")
            onTriggered: viewer.controller.copySelection(false)
        }
        Basic.MenuItem {
            objectName: "copyLogMessages"
            text: qsTranslate("LogWindow", "Copy Message Only")
            onTriggered: viewer.controller.copySelection(true)
        }
    }
}
