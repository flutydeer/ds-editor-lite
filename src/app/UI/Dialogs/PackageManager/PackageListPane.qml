pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Ui
import "qrc:/ui/ScreenGeometry.js" as Geometry

FocusScope {
    id: pane
    required property QtObject controller
    required property font controlFont
    property point rootOrigin
    readonly property var colors: controller.packageColors
    readonly property color surface: colors["surface.window"]

    FontMetrics { id: titleMetrics; font.family: pane.controlFont.family; font.pixelSize: 13 }
    FontMetrics { id: detailMetrics; font.family: pane.controlFont.family; font.pixelSize: 12 }

    Rectangle { anchors.fill: parent; color: pane.surface }
    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: pane.colors["border.subtle"]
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
            colors: pane.colors
            font: pane.controlFont
            originRoot: pane
            rootOrigin: pane.rootOrigin
            underlyingColor: pane.surface
            underlay: fill
            implicitWidth: contentItem.implicitWidth + 24
            outlined: false
            text: qsTranslate("PackageManagerDialog", "&Install...")
            enabled: pane.controller.installAvailable
        }
        Ui.ScreenLabel {
            objectName: "packageCount"
            anchors.right: parent.right
            width: implicitWidth
            height: parent.height
            originRoot: pane
            rootOrigin: pane.rootOrigin
            font: pane.controlFont
            color: pane.colors["control.foreground.disabled"]
            backgroundColor: pane.surface
            text: pane.controller.packageCountText
        }
    }

    Ui.ThemedTextField {
        id: search
        objectName: "packageSearch"
        anchors.top: actions.bottom
        anchors.topMargin: 6
        anchors.left: actions.left
        anchors.right: actions.right
        colors: pane.colors
        font: pane.controlFont
        originRoot: pane
        rootOrigin: pane.rootOrigin
        underlyingColor: pane.surface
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
            colors: pane.colors
            originRoot: pane
            rootOrigin: pane.rootOrigin
            underlyingColor: search.surface
            Accessible.name: qsTranslate("QLineEdit", "Clear")
            contentItem: Ui.ScreenPixmapIcon {
                glyph: "dismiss_16_regular"
                tint: pane.colors["text.secondary"]
                originRoot: pane
                rootOrigin: pane.rootOrigin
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
        anchors.topMargin: 6
        anchors.left: actions.left
        anchors.right: actions.right
        anchors.bottom: parent.bottom
        clip: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        flickableDirection: Flickable.VerticalFlick
        model: pane.controller.packages
        currentIndex: pane.controller.currentPackageRow
        Accessible.role: Accessible.List

        function syncScrollbar() {
            bar.setMetrics(Math.max(0, Math.round(contentHeight - height)),
                           Math.max(1, Math.round(height)), 20, Math.round(contentY - originY))
        }

        onContentYChanged: syncScrollbar()
        onContentHeightChanged: syncScrollbar()
        onHeightChanged: syncScrollbar()
        onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)

        Keys.onPressed: event => {
            if (!count)
                return
            let row = pane.controller.currentPackageRow
            const pageSize = Math.max(1, Math.floor(height / (16 + titleMetrics.height + detailMetrics.height)))
            switch (event.key) {
            case Qt.Key_Up: row = Math.max(0, row - 1); break
            case Qt.Key_Down: row = Math.min(count - 1, row + 1); break
            case Qt.Key_PageUp: row = Math.max(0, row - pageSize); break
            case Qt.Key_PageDown: row = Math.min(count - 1, row + pageSize); break
            case Qt.Key_Home: row = 0; break
            case Qt.Key_End: row = count - 1; break
            default: return
            }
            pane.controller.selectPackage(row)
            event.accepted = true
        }

        delegate: Item {
            id: row
            required property int index
            required property string packageId
            required property string packageVendor
            required property string packageVersion
            readonly property bool selected: pane.controller.currentPackageRow === index
            readonly property color fill: pane.colors[selected ? "selection.fill" : "accent.subtle"]
            readonly property color backdrop: selected || hover.hovered ? Qt.tint(pane.surface, fill) : pane.surface
            width: list.width
            height: 16 + titleMetrics.height + detailMetrics.height
            Accessible.role: Accessible.ListItem
            Accessible.name: packageId
            Accessible.description: packageVendor + " " + packageVersion
            Accessible.selected: selected
            Accessible.onPressAction: select()

            function select() {
                list.forceActiveFocus(Qt.MouseFocusReason)
                pane.controller.selectPackage(index)
            }

            Ui.ScreenControlShape {
                anchors.fill: parent
                anchors.topMargin: 2
                anchors.bottomMargin: 2
                visible: row.selected || hover.hovered
                radius: 4
                fill: row.fill
                originRoot: pane
                rootOrigin: pane.rootOrigin
            }

            Ui.ScreenLabel {
                x: 8; y: 6
                width: Math.max(0, row.width - 16)
                height: titleMetrics.height
                text: row.packageId
                font: titleMetrics.font
                elide: Qt.ElideRight
                color: pane.colors[row.selected ? "accent.default" : "text.primary"]
                backgroundColor: row.backdrop
                originRoot: pane
                rootOrigin: pane.rootOrigin
            }

            Ui.ScreenLabel {
                x: 8
                y: 10 + titleMetrics.ascent
                width: Math.max(0, version.x - x - 4)
                height: detailMetrics.height
                text: row.packageVendor
                font: detailMetrics.font
                elide: Qt.ElideRight
                color: version.color
                backgroundColor: row.backdrop
                originRoot: pane
                rootOrigin: pane.rootOrigin
            }

            Ui.ScreenLabel {
                id: version
                anchors.right: parent.right
                anchors.rightMargin: 8
                y: 10 + titleMetrics.ascent
                width: implicitWidth
                height: detailMetrics.height
                text: row.packageVersion
                font: detailMetrics.font
                color: pane.colors[row.selected ? "accent.default" : "text.secondary"]
                backgroundColor: row.backdrop
                originRoot: pane
                rootOrigin: pane.rootOrigin
            }

            HoverHandler { id: hover }
            TapHandler { onTapped: row.select() }
        }
    }

    Ui.EditorScrollBar {
        id: bar
        anchors.right: parent.right
        anchors.top: list.top
        anchors.bottom: list.bottom
        width: 12
        orientation: Qt.Vertical
        visible: maximumValue > 0
        menuColors: pane.colors
        handleFill: pane.colors["scrollbar.handle"]
        handleHover: pane.colors["scrollbar.handleHover"]
        handlePressed: pane.colors["scrollbar.handlePressed"]
        readonly property point origin: Geometry.screenOrigin(bar, pane, pane.rootOrigin)
        readonly property point snap: Geometry.snapOffset(origin, pane.rootOrigin, Screen.devicePixelRatio)
        pixelOffset: Geometry.paintOffset(pane.rootOrigin, snap, Screen.devicePixelRatio)
        onInteractionStarted: list.cancelFlick()
        onValueChanged: {
            if (Math.abs(list.contentY - list.originY - value) > 0.5)
                list.contentY = value + list.originY
        }
    }
    Component.onCompleted: list.syncScrollbar()
}
