pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

FocusScope {
    id: form
    objectName: "audioResourceView"
    focus: true
    required property var controller
    required property var colors
    required property font controlFont
    required property point rootOrigin
    readonly property int spacing: 6
    readonly property color surface: colors["surface.window"]
    readonly property int headerPadding: 4
    readonly property int headerDividerWidth: 1
    readonly property int cellPadding: 7
    readonly property var initialWidths: controller.columnWidths(
        controlFont, 2 * headerPadding + headerDividerWidth, 2 * cellPadding)
    readonly property int rowHeight: Math.ceil(metrics.height) + 10
    // The table's preferred size includes its header and scroll bars.
    implicitWidth: Math.max(256, buttons.implicitWidth)
    implicitHeight: 192 + spacing + buttons.implicitHeight

    FontMetrics { id: metrics; font: form.controlFont }

    component Label: Ui.ScreenLabel {
        font: form.controlFont
        originRoot: form
        rootOrigin: form.rootOrigin
        elide: Qt.ElideRight
    }

    component Action: Ui.ThemedTextButton {
        colors: form.colors
        font: form.controlFont
        originRoot: form
        rootOrigin: form.rootOrigin
        underlyingColor: form.surface
        // The button's styled backing and face both use this fill.
        underlay: fill
        outlined: false
        implicitWidth: contentItem.implicitWidth + 24
    }

    Basic.HorizontalHeaderView {
        id: header
        objectName: "audioResourceHeader"
        anchors.top: parent.top
        width: table.width
        height: 32
        clip: true
        focusPolicy: Qt.NoFocus
        syncView: table
        movableColumns: true
        delegate: Rectangle {
            id: heading
            required property int column
            required property string display
            implicitHeight: 32
            topLeftRadius: column === 0 ? 4 : 0
            topRightRadius: column === table.columns - 1 ? 4 : 0
            color: hover.hovered ? Qt.tint(form.colors["surface.raised"], form.colors["control.fill.hover"])
                                 : form.colors["surface.raised"]
            Accessible.role: Accessible.ColumnHeader
            Accessible.name: display
            HoverHandler { id: hover }
            Label {
                anchors.fill: parent
                anchors.leftMargin: form.headerPadding
                anchors.rightMargin: form.headerPadding + form.headerDividerWidth
                text: heading.display
                color: form.colors["text.primary"]
                backgroundColor: heading.color
            }
            Rectangle {
                anchors.right: parent.right
                width: form.headerDividerWidth
                height: parent.height
                color: form.colors["border.subtle"]
            }
        }
    }

    TableView {
        id: table
        objectName: "audioResourceTable"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: verticalBar.gutter
        anchors.top: header.bottom
        anchors.bottom: buttons.top
        anchors.bottomMargin: form.spacing + horizontalBar.gutter
        model: form.controller
        selectionModel: ItemSelectionModel {}
        selectionBehavior: TableView.SelectRows
        selectionMode: TableView.SingleSelection
        focusPolicy: Qt.StrongFocus
        focus: true
        keyNavigationEnabled: false
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        clip: true
        Accessible.role: Accessible.Table
        onCurrentRowChanged: {
            form.controller.selectRow(currentRow)
            if (currentRow >= 0 && !activeFocus)
                forceActiveFocus(Qt.MouseFocusReason)
        }
        onWidthChanged: forceLayout()

        function baseWidth(column: int): real {
            const explicit = explicitColumnWidth(column)
            if (explicit >= 0)
                return Math.max(24, explicit)
            const modelColumn = index(0, column).column
            return form.initialWidths[modelColumn >= 0 ? modelColumn : column]
        }

        columnWidthProvider: column => {
            const natural = baseWidth(column)
            if (column !== columns - 1)
                return natural
            let otherWidth = 0
            for (let c = 0; c < column; ++c)
                otherWidth += baseWidth(c)
            return Math.max(natural, width - otherWidth)
        }
        rowHeightProvider: () => form.rowHeight

        function select(row: int) {
            if (row < 0 || row >= rows)
                return
            selectionModel.setCurrentIndex(index(row, Math.max(0, currentColumn)),
                                           ItemSelectionModel.ClearAndSelect | ItemSelectionModel.Rows)
            positionViewAtRow(row, TableView.Contain)
        }

        property string searchPrefix
        Timer {
            id: searchTimeout
            interval: Qt.styleHints.keyboardInputInterval
            onTriggered: table.searchPrefix = ""
        }
        function search(text: string) {
            const repeated = searchPrefix.length === 1 && searchPrefix === text
            const start = Math.max(0, currentRow + (searchPrefix.length && !repeated ? 0 : 1))
            searchPrefix = repeated ? text : searchPrefix + text
            searchTimeout.restart()
            for (let i = 0; i < rows; ++i) {
                const row = (start + i) % rows
                if (model.data(model.index(row, 0), Qt.DisplayRole).toLocaleLowerCase().startsWith(searchPrefix)) {
                    select(row)
                    break
                }
            }
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                select(event.key === Qt.Key_Home ? 0 : rows - 1)
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down
                       || event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                const page = Math.max(1, Math.floor(height / form.rowHeight))
                const step = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1
                           : event.key === Qt.Key_PageUp ? -page : page
                select(currentRow < 0 ? 0 : Math.max(0, Math.min(rows - 1, currentRow + step)))
            } else if (!(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                       && event.text.length && event.text.charCodeAt(0) >= 32) {
                search(event.text.toLocaleLowerCase())
            } else {
                return
            }
            event.accepted = true
        }

        readonly property int hoveredRow: bodyHover.hovered
            ? cellAtPosition(Qt.point(bodyHover.point.position.x + contentX,
                                      bodyHover.point.position.y + contentY), false).y : -1
        HoverHandler { id: bodyHover }
        delegate: Rectangle {
            id: cell
            required property int row
            required property int column
            required property string display
            readonly property bool selected: row === table.currentRow
            readonly property bool hovered: row === table.hoveredRow
            objectName: "audioResourceCell" + row + "_" + column
            // Keep the hover background under the cell tint, including for translucent themes.
            readonly property color underlay: hovered
                ? Qt.tint(form.surface, form.colors["control.fill.hover"]) : form.surface
            color: Qt.tint(underlay, selected
                ? form.colors[hovered ? "selection.hoverFill" : "selection.fill"]
                : hovered ? form.colors["control.fill.hover"] : "transparent")
            Accessible.role: Accessible.Cell
            Accessible.name: display
            Accessible.selected: selected
            Accessible.onPressAction: table.select(row)
            Label {
                anchors.fill: parent
                anchors.leftMargin: form.cellPadding
                anchors.rightMargin: form.cellPadding
                text: cell.display
                color: form.colors[cell.selected ? "text.accent" : "text.primary"]
                backgroundColor: cell.color
            }
        }
        Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
            id: verticalBar
            viewport: table
            colors: form.colors
            headerItem: header
            needed: table.contentHeight > buttons.y - form.spacing - table.y
                    - (table.contentWidth > form.width ? horizontalBar.extent : 0)
        }
        Basic.ScrollBar.horizontal: Ui.ScrollAreaBar {
            id: horizontalBar
            viewport: table
            colors: form.colors
            needed: table.contentWidth > table.width
        }
    }

    Row {
        id: buttons
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        spacing: form.spacing
        Action {
            objectName: "audioResourceRelink"
            text: qsTranslate("AudioResourcePage", "Relink...")
            enabled: form.controller.canRelink
            onClicked: form.controller.relink()
        }
        Action {
            objectName: "audioResourceConfirm"
            text: qsTranslate("AudioResourcePage", "Confirm")
            enabled: form.controller.canConfirm
            onClicked: form.controller.confirm()
        }
    }
}
