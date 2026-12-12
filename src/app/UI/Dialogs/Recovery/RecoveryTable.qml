pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQml.Models

FocusScope {
    id: form
    required property var dialog
    required property var projects
    required property font controlFont
    property point rootOrigin
    readonly property var colors: dialog.dialogColors
    readonly property int rowHeight: Math.ceil(metrics.height) + 8
    readonly property int projectWidth: columnWidth(0, 35)
    readonly property int backupWidth: columnWidth(2, 14)
    implicitWidth: 256
    implicitHeight: 192
    focus: true

    FontMetrics { id: metrics; font: form.controlFont }

    function columnWidth(column: int, padding: int): int {
        let width = metrics.advanceWidth(projects.headerData(column, Qt.Horizontal, Qt.DisplayRole)) + 9
        for (let row = 0; row < projects.rowCount(); ++row) {
            const text = projects.data(projects.index(row, column), Qt.DisplayRole)
            width = Math.max(width, metrics.advanceWidth(text) + padding)
        }
        return Math.ceil(width)
    }

    component Label: ScreenLabel {
        font: form.controlFont
        originRoot: form
        rootOrigin: form.rootOrigin
        elide: Qt.ElideRight
        color: form.colors["text.primary"]
    }

    Basic.HorizontalHeaderView {
        id: header
        width: table.width
        height: 32
        syncView: table
        clip: true
        focusPolicy: Qt.NoFocus
        delegate: Rectangle {
            id: heading
            required property int column
            required property string display
            implicitHeight: 32
            topLeftRadius: column === 0 ? 4 : 0
            topRightRadius: column === table.columns - 1 ? 4 : 0
            color: form.colors[hover.hovered ? "control.fill.hover" : "surface.raised"]
            HoverHandler { id: hover }
            Label {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 5
                text: heading.display
                backgroundColor: heading.color
            }
            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: form.colors["border.subtle"]
            }
        }
    }

    TableView {
        id: table
        objectName: "recoveryProjects"
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.bottomMargin: horizontal.gutter
        width: Math.max(0, form.width - vertical.gutter)
        model: form.projects
        selectionModel: ItemSelectionModel { model: table.model }
        selectionBehavior: TableView.SelectionDisabled
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        focus: true
        activeFocusOnTab: true
        rowHeightProvider: row => form.rowHeight
        columnWidthProvider: column => {
            if (column === 0)
                return form.projectWidth
            const backup = explicitColumnWidth(2)
            const width = backup >= 0 ? Math.max(24, backup) : form.backupWidth
            return column === 2 ? width : Math.max(24, table.width - form.projectWidth - width)
        }
        onWidthChanged: forceLayout()
        Keys.onSpacePressed: if (currentRow >= 0) form.dialog.toggleProject(currentRow)

        delegate: Rectangle {
            id: cell
            required property int row
            required property int column
            required property var model
            color: form.colors[hover.hovered ? "control.fill.hover" : "surface.window"]
            HoverHandler { id: hover }
            Label {
                anchors.fill: parent
                anchors.leftMargin: cell.column === 0 ? 27 : 7
                anchors.rightMargin: 7
                text: cell.model.display
                backgroundColor: cell.color
            }
            Loader {
                active: cell.column === 0
                x: 7
                y: Math.round((cell.height - height) / 2)
                sourceComponent: DialogCheckBox {
                    width: 13
                    height: 13
                    indicator.width: 13
                    colors: form.colors
                    originRoot: form
                    rootOrigin: form.rootOrigin
                    focusPolicy: Qt.NoFocus
                    checked: cell.model.checked === Qt.Checked
                    Accessible.name: cell.model.display
                    onClicked: {
                        table.selectionModel.setCurrentIndex(table.index(cell.row, 0), ItemSelectionModel.NoUpdate)
                        table.forceActiveFocus(Qt.MouseFocusReason)
                        form.dialog.toggleProject(cell.row)
                    }
                }
            }
        }

        Basic.ScrollBar.vertical: ScrollAreaBar {
            id: vertical
            viewport: table
            headerItem: header
            colors: form.colors
            needed: form.projects.rowCount() * form.rowHeight > form.height - header.height
                    - (form.projectWidth + form.backupWidth + 24 > form.width ? horizontal.extent : 0)
        }
        Basic.ScrollBar.horizontal: ScrollAreaBar {
            id: horizontal
            viewport: table
            colors: form.colors
            needed: table.contentWidth > table.width
        }
    }
}
