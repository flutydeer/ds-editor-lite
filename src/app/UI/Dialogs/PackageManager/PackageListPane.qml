pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

FocusScope {
    id: pane
    required property QtObject controller
    required property font controlFont
    readonly property color surface: Theme.surfaceWindow
    // Keep the row layout in whole-pixel font metrics.
    readonly property int rowHeight: 16
        + Math.round(titleMetrics.ascent) + Math.round(titleMetrics.descent)
        + Math.round(detailMetrics.ascent) + Math.round(detailMetrics.descent)
    readonly property int detailTop: 10 + Math.round(titleMetrics.ascent)

    FontMetrics { id: titleMetrics; font.family: pane.controlFont.family; font.pixelSize: UiMetrics.labelPixels }
    FontMetrics { id: detailMetrics; font.family: pane.controlFont.family; font.pixelSize: UiMetrics.captionPixels }

    Rectangle { anchors.fill: parent; color: pane.surface }
    PixelAlignedRect {
        edge: Qt.RightEdge
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: Theme.borderSubtle
    }

    Item {
        id: actions
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 12
        height: install.height
        Ui.ThemedTextButton {
            id: install
            objectName: "packageInstall"
            font: pane.controlFont
            outlined: false
            text: qsTranslate("PackageManagerDialog", "&Install...")
            enabled: pane.controller.installAvailable
        }
        Ui.ThemedLabel {
            objectName: "packageCount"
            anchors.right: parent.right
            width: implicitWidth
            height: parent.height
            font: pane.controlFont
            color: Theme.controlForegroundDisabled
            text: pane.controller.packageCountText
        }
    }

    Ui.ThemedTextField {
        id: search
        objectName: "packageSearch"
        anchors.top: actions.bottom
        anchors.topMargin: UiMetrics.controlSpacing
        anchors.left: actions.left
        anchors.right: actions.right
        font: pane.controlFont
        rightPadding: clearButton.visible ? clearButton.width + 4 : 9
        placeholderText: qsTranslate("PackageManagerDialog", "Search...")
        Accessible.name: placeholderText
        onTextChanged: pane.controller.filterPackages(text)

        Ui.ThemedTextButton {
            id: clearButton
            objectName: "clearPackageSearch"
            anchors.right: parent.right
            anchors.rightMargin: 3
            anchors.verticalCenter: parent.verticalCenter
            width: 22
            height: 22
            visible: search.text.length > 0
            focusPolicy: Qt.NoFocus
            outlined: false
            Accessible.name: qsTranslate("PackageManagerDialog", "Clear")
            contentItem: Ui.EditorIcon {
                glyph: "dismiss_16_regular"
                tint: Theme.textSecondary
            }
            onClicked: {
                search.clear()
                search.forceActiveFocus()
            }
        }
    }

    ListView {
        id: list
        objectName: "packageList"
        anchors.top: search.bottom
        anchors.topMargin: UiMetrics.controlSpacing
        anchors.left: actions.left
        anchors.right: actions.right
        anchors.bottom: parent.bottom
        clip: true
        activeFocusOnTab: true
        Ui.ScrollGesture { viewport: list }
        keyNavigationEnabled: false
        flickableDirection: Flickable.VerticalFlick
        model: pane.controller.packages
        currentIndex: pane.controller.currentPackageRow
        Accessible.role: Accessible.List

        onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)

        Ui.RowNavigation {
            id: navigation
            view: list
            rowHeight: pane.rowHeight
            onNavigate: row => pane.controller.selectPackage(row)
        }
        Keys.onPressed: event => navigation.handle(event)

        delegate: Item {
            id: row
            required property int index
            required property string packageId
            required property string packageVendor
            required property string packageVersion
            readonly property bool selected: pane.controller.currentPackageRow === index
            readonly property color fill: selected ? Theme.listSelectionFill : Theme.listHoverFill
            width: list.width
            height: pane.rowHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: packageId
            Accessible.description: packageVendor + " " + packageVersion
            Accessible.selected: selected
            Accessible.onPressAction: tap.activate(Qt.NoModifier, Qt.point(0, 0))

            Ui.ControlSurface {
                anchors.fill: parent
                anchors.topMargin: 2
                anchors.bottomMargin: 2
                visible: row.selected || hover.hovered
                radius: UiMetrics.fieldRadius
                fill: row.fill
            }

            Ui.ThemedLabel {
                x: 8; y: 6
                width: Math.max(0, row.width - 16)
                height: titleMetrics.height
                text: row.packageId
                font: titleMetrics.font
                elide: Qt.ElideRight
                color: row.selected ? Theme.listSelectionForeground : Theme.textPrimary
            }

            Ui.ThemedLabel {
                x: 8
                y: pane.detailTop
                width: Math.max(0, version.x - x - 4)
                height: detailMetrics.height
                text: row.packageVendor
                font: detailMetrics.font
                elide: Qt.ElideRight
                color: version.color
            }

            Ui.ThemedLabel {
                id: version
                x: parent.width - 8 - Math.round(detailMetrics.advanceWidth(text))
                y: pane.detailTop
                width: implicitWidth
                height: detailMetrics.height
                text: row.packageVersion
                font: detailMetrics.font
                color: row.selected ? Theme.listSelectionForeground : Theme.textSecondary
            }

            HoverHandler { id: hover }
            Ui.RowTapHandler {
                id: tap
                view: list
                onActivated: pane.controller.selectPackage(row.index)
            }
        }
    }

    Ui.ViewportOverlayBar {
        viewport: list
        geometryHost: pane
    }
}
