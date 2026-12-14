pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQml.Models

FocusScope {
    id: form
    required property var dialog
    required property var projects
    readonly property font controlFont: ScreenControlStyle.controlFont
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    readonly property int rowHeight: Math.ceil(metrics.height) + 8
    readonly property int cellPadding: 7
    readonly property int checkSize: 13
    readonly property int projectInset: checkSize + 2 * cellPadding
    readonly property int headerPadding: 4
    readonly property int headerHeight: 32
    readonly property int minimumColumnWidth: 24
    readonly property var textWidths: dialog.columnTextWidths(controlFont)
    readonly property int projectWidth: columnWidth(0, projectInset + cellPadding + 1)
    readonly property int backupWidth: columnWidth(2, 2 * cellPadding)
    implicitWidth: 256
    implicitHeight: 192
    focus: true

    FontMetrics { id: metrics; font: form.controlFont }

    function columnWidth(column: int, padding: real): int {
        const title = projects.headerData(column, Qt.Horizontal, Qt.DisplayRole)
        const headerWidth = metrics.advanceWidth(title) + 2 * headerPadding + 1
        return Math.ceil(Math.max(textWidths[column] + padding, headerWidth))
    }

    component Label: ScreenLabel {
        font: form.controlFont
        originRoot: form
        rootOrigin: form.rootOrigin
        elide: Qt.ElideRight
        color: Theme.textPrimary
    }

    Basic.HorizontalHeaderView {
        id: header
        width: table.width
        height: form.headerHeight
        syncView: table
        clip: true
        focusPolicy: Qt.NoFocus
        delegate: Rectangle {
            id: heading
            required property int column
            required property string display
            implicitHeight: form.headerHeight
            topLeftRadius: column === 0 ? 4 : 0
            topRightRadius: column === table.columns - 1 ? 4 : 0
            color: hover.hovered ? Theme.controlFillHover : Theme.surfaceRaised
            HoverHandler { id: hover }
            Label {
                anchors.fill: parent
                anchors.leftMargin: form.headerPadding
                anchors.rightMargin: form.headerPadding + 1
                text: heading.display
                backgroundColor: heading.color
            }
            PixelAlignedRect {
                edge: Qt.RightEdge
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.borderSubtle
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
            const width = backup >= 0 ? Math.max(form.minimumColumnWidth, backup) : form.backupWidth
            return column === 2 ? width : Math.max(form.minimumColumnWidth, table.width - form.projectWidth - width)
        }
        onWidthChanged: forceLayout()
        Keys.onSpacePressed: if (currentRow >= 0) form.dialog.toggleProject(currentRow)

        delegate: Rectangle {
            id: cell
            required property int row
            required property int column
            required property var model
            color: hover.hovered ? Theme.controlFillHover : Theme.surfaceWindow
            HoverHandler { id: hover }
            Label {
                anchors.fill: parent
                anchors.leftMargin: cell.column === 0 ? form.projectInset : form.cellPadding
                anchors.rightMargin: form.cellPadding
                text: cell.model.display
                backgroundColor: cell.color
            }
            Loader {
                active: cell.column === 0
                x: form.cellPadding
                y: Math.round((cell.height - height) / 2)
                sourceComponent: DialogCheckBox {
                    width: form.checkSize
                    height: form.checkSize
                    indicator.width: form.checkSize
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
            needed: form.projects.rowCount() * form.rowHeight > form.height - header.height
                    - (form.projectWidth + form.backupWidth + form.minimumColumnWidth > form.width
                       ? horizontal.extent : 0)
        }
        Basic.ScrollBar.horizontal: ScrollAreaBar {
            id: horizontal
            viewport: table
            needed: table.contentWidth > table.width
        }
    }
}
