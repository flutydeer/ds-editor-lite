pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQml.Models

ScreenRoot {
    id: viewer
    required property QtObject controller
    required property QtObject viewport
    readonly property var messages: controller.messages
    readonly property ItemSelectionModel selection: controller.selection
    readonly property font controlFont: ControlStyle.controlFont
    required property font logFont
    required property int windowMargin
    readonly property int spacing: UiMetrics.controlSpacing
    readonly property int rowExtent: viewport.rowExtent
    required property int rowTextTop

    FocusDismissal {}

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
            font: viewer.controlFont
            model: viewer.controller.levelNames
            showIndicator: false
            Layout.preferredWidth: ControlStyle.widestText(model, font) + 46
            Accessible.name: currentText
            onActivated: (index) => viewer.controller.selectLevel(index)
        }
        ThemedChoice {
            id: tag
            objectName: "logTag"
            font: viewer.controlFont
            model: viewer.controller.tagNames
            showIndicator: false
            currentIndex: viewer.controller.tagIndex
            Layout.preferredWidth: Math.max(160, ControlStyle.widestText(model, font) + 46)
            Accessible.name: currentText
            onActivated: index => viewer.controller.selectTag(index)
        }
        ThemedTextField {
            id: search
            objectName: "logSearch"
            focus: Qt.styleHints.tabFocusBehavior !== Qt.TabFocusAllControls
                   && (Qt.styleHints.tabFocusBehavior & Qt.TabFocusTextControls) !== 0
            font: viewer.controlFont
            Layout.fillWidth: true
            Layout.minimumWidth: 30
            placeholderText: qsTranslate("LogWindow", "Search message or tag")
            Accessible.name: qsTranslate("LogWindow", "Search message or tag")
            rightPadding: text.length ? 27 : 9
            onTextChanged: viewer.messages.setSearchText(text)
            Basic.ToolButton {
                visible: search.text.length > 0
                width: UiMetrics.compactHeight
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
        DialogCheckBox {
            id: follow
            objectName: "logFollow"
            checked: viewer.viewport.following
            font: viewer.controlFont
            text: qsTranslate("LogWindow", "Auto-scroll")
            implicitHeight: UiMetrics.controlHeight
            onToggled: viewer.viewport.following = checked
        }
        ThemedTextButton {
            objectName: "logClear"
            text: qsTranslate("LogWindow", "Clear")
            font: viewer.controlFont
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
        ControlSurface {
            anchors.fill: parent
            radius: UiMetrics.fieldRadius
            fill: tableFrame.color
            stroke: Theme.borderDefault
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
                ThemedLabel {
                    anchors.fill: parent
                    text: parent.display
                    font: viewer.logFont
                    color: Theme.textPrimary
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
            ScrollGesture {
                viewport: table
                onPositionRequested: offset => viewer.viewport.following = offset.y >= rangeY
            }
            animate: false
            // TableView reads the content height during layout, before it publishes its new rows.
            contentHeight: viewer.messages.count * viewer.rowExtent
            columnWidthProvider: column => viewer.viewport.columnWidth(column, width,
                [explicitColumnWidth(0), explicitColumnWidth(1), explicitColumnWidth(2), explicitColumnWidth(3)])
            rowHeightProvider: row => viewer.rowExtent
            onWidthChanged: viewer.viewport.requestRestore(true)
            onRowsChanged: viewer.viewport.resize(rows, height)
            onHeightChanged: viewer.viewport.resize(rows, height)
            onLayoutChanged: viewer.viewport.layoutReady(topRow)
            onMovementEnded: viewer.viewport.following = atYEnd
            function rowOffset() {
                if (topRow < 0 || leftColumn < 0)
                    return 0
                // Filtering can move the loaded rows within the Flickable's content item.
                const first = itemAtCell(Qt.point(leftColumn, topRow))
                return first ? topRow * viewer.rowExtent + contentY - first.y : 0
            }
            Connections {
                target: viewer.viewport
                function onRestoreRequested(resizeColumns) {
                    if (resizeColumns)
                        table.forceLayout()
                    viewer.viewport.restore(table.topRow, table.rowOffset())
                }
                function onAlignFirstRow() {
                    // Filtering can rebase the visible cells in a short table.
                    const first = table.itemAtCell(Qt.point(Math.max(0, table.leftColumn), 0))
                    if (first)
                        table.contentY = first.y
                    else
                        table.positionViewAtRow(0, TableView.AlignTop)
                }
                function onAlignLastRow() {
                    table.positionViewAtRow(table.rows - 1, TableView.AlignBottom)
                }
                function onAlignRow(row, inset) {
                    table.positionViewAtRow(row, TableView.AlignTop, inset)
                }
                function onScrollHorizontally(delta) {
                    const maximum = table.originX + Math.max(0, table.contentWidth - table.width)
                    table.contentX = Math.max(table.originX, Math.min(maximum, table.contentX + delta))
                }
            }
            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse
                onWheel: event => {
                    viewer.viewport.wheel(event.pixelDelta, event.angleDelta, event.modifiers, table.rowOffset())
                    event.accepted = true
                }
            }
            RowNavigation {
                id: navigation
                view: table
                rowCount: table.rows
                currentRow: table.currentRow
                rowHeight: viewer.rowExtent
                onNavigate: (next, modifiers) => viewer.controller.navigateToRow(next, modifiers, table.rowOffset())
            }
            Keys.onPressed: (event) => {
                if (event.matches(StandardKey.SelectAll)) {
                    viewer.controller.selectAllRows()
                    event.accepted = true
                } else {
                    navigation.handle(event)
                }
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
                ThemedLabel {
                    anchors.fill: parent
                    anchors.leftMargin: 3
                    anchors.rightMargin: 3
                    anchors.topMargin: viewer.rowTextTop
                    text: cell.display
                    font: viewer.logFont
                    color: cell.levelColor
                    verticalAlignment: Qt.AlignTop
                    elide: Qt.ElideRight
                }
                RowTapHandler {
                    view: table
                    onActivated: modifiers => viewer.controller.selectRow(cell.row, modifiers)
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
            readonly property real travel: viewer.viewport.travel
            size: viewer.viewport.pageFraction
            position: travel > 0 ? Math.max(0, Math.min(1, table.rowOffset() / travel)) * (1 - size) : 0
            onPositionChanged: if (pressed && size < 1) {
                const offset = position + size >= 0.9999 ? travel : travel * position / (1 - size)
                viewer.viewport.seek(offset)
            }
        }
        Basic.SelectionRectangle { target: table }
    }

    Shortcut {
        sequences: [StandardKey.Copy]
        enabled: !search.activeFocus && viewer.selection.hasSelection
        onActivated: viewer.controller.copySelection(false)
    }
    ThemedMenu {
        id: copyMenu
        objectName: "logContextMenu"
        QuickMenuChoice {
            menuFont: copyMenu.font
            text: qsTranslate("LogWindow", "Copy")
            onTriggered: viewer.controller.copySelection(false)
        }
        QuickMenuChoice {
            menuFont: copyMenu.font
            objectName: "copyLogMessages"
            text: qsTranslate("LogWindow", "Copy Message Only")
            onTriggered: viewer.controller.copySelection(true)
        }
    }
}
