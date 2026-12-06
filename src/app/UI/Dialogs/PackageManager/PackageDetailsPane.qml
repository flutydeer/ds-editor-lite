pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Ui
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: pane
    required property QtObject controller
    required property font controlFont
    required property Item originRoot
    required property point rootOrigin
    readonly property var colors: controller.packageColors
    readonly property color surface: colors["surface.window"]
    readonly property var selectedPackage: controller.packageDetails
    readonly property bool hasPackage: selectedPackage.id !== undefined
    readonly property real minimumWidth: Math.max(240, actions.implicitWidth + 152)

    function labelFont(pixelSize) {
        return Qt.font({family: controlFont.family, pixelSize: pixelSize})
    }

    Rectangle { anchors.fill: parent; color: pane.surface }

    Ui.ScreenLabel {
        objectName: "packageDetailsPlaceholder"
        x: 12
        width: parent.width - 24
        height: parent.height
        visible: !pane.hasPackage
        text: qsTranslate("PackageManagerDialog", "Select a package to view details")
        font: pane.controlFont
        horizontalAlignment: Qt.AlignHCenter
        color: pane.colors["control.foreground.disabled"]
        backgroundColor: pane.surface
        originRoot: pane.originRoot
        rootOrigin: pane.rootOrigin
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    Item {
        id: selected
        objectName: "packageDetails"
        anchors.fill: parent
        visible: pane.hasPackage

        Item {
            id: header
            width: parent.width
            height: Math.max(metadata.implicitHeight, actions.implicitHeight) + 32

            Column {
                id: metadata
                x: 28
                width: Math.max(0, actions.x - x - 8)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Ui.ScreenLabel {
                    objectName: "packageId"
                    width: parent.width
                    height: implicitHeight
                    text: pane.selectedPackage.id ?? ""
                    font: pane.labelFont(24)
                    color: pane.colors["text.emphasis"]
                    backgroundColor: pane.surface
                    elide: Qt.ElideRight
                    originRoot: pane.originRoot
                    rootOrigin: pane.rootOrigin
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Item {
                    width: parent.width
                    height: Math.max(vendor.implicitHeight, version.implicitHeight)
                    DescriptionLabel {
                        id: vendor
                        objectName: "packageVendor"
                        width: Math.min(implicitWidth, Math.max(0, parent.width - version.width - 16))
                        text: pane.selectedPackage.vendor ?? ""
                    }
                    DescriptionLabel {
                        id: version
                        objectName: "packageVersion"
                        x: vendor.width + 16
                        width: implicitWidth
                        text: pane.selectedPackage.version ?? ""
                    }
                }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: 28
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                ActionButton {
                    objectName: "openPackageWebsite"
                    visible: pane.selectedPackage.websiteAvailable === true
                    text: qsTranslate("PackageDetailsHeader", "Open Website...")
                    onClicked: pane.controller.openPackageWebsite()
                }
                ActionButton {
                    objectName: "verifyPackage"
                    text: qsTranslate("PackageDetailsHeader", "Verify")
                    onClicked: pane.controller.verifyPackage()
                }
                ActionButton {
                    objectName: "uninstallPackage"
                    text: qsTranslate("PackageDetailsHeader", "Uninstall")
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: pane.colors["border.subtle"]
            }
        }

        Flickable {
            id: scroll
            objectName: "packageDetailsScroll"
            anchors.top: header.bottom
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            contentHeight: cards.implicitHeight + 2 * cards.y

            function syncScrollbar() {
                bar.setMetrics(Math.max(0, Math.round(contentHeight - height)),
                               Math.max(1, Math.round(height)), 20, Math.round(contentY))
            }
            onContentYChanged: syncScrollbar()
            onContentHeightChanged: syncScrollbar()
            onHeightChanged: syncScrollbar()
            Component.onCompleted: syncScrollbar()

            Column {
                id: cards
                x: 21
                y: 21
                width: scroll.width - 2 * x
                spacing: 12
                TextCard {
                    objectName: "packageDescription"
                    width: parent.width
                    title: qsTranslate("DescriptionCard", "Description")
                    text: pane.selectedPackage.description ?? ""
                    rich: pane.selectedPackage.descriptionRich === true
                }
                TextCard {
                    objectName: "packageReadme"
                    width: parent.width
                    title: qsTranslate("ReadMeCard", "ReadMe")
                    text: pane.selectedPackage.readme ?? ""
                    rich: pane.selectedPackage.readmeRich === true
                }
            }
        }

        Ui.EditorScrollBar {
            id: bar
            anchors.right: parent.right
            anchors.top: scroll.top
            anchors.bottom: scroll.bottom
            width: 12
            orientation: Qt.Vertical
            visible: maximumValue > 0
            menuColors: pane.colors
            handleFill: pane.colors["scrollbar.handle"]
            handleHover: pane.colors["scrollbar.handleHover"]
            handlePressed: pane.colors["scrollbar.handlePressed"]
            readonly property point origin: Geometry.screenOrigin(bar, pane.originRoot, pane.rootOrigin)
            readonly property point snap: Geometry.snapOffset(origin, pane.rootOrigin, Screen.devicePixelRatio)
            pixelOffset: Geometry.paintOffset(pane.rootOrigin, snap, Screen.devicePixelRatio)
            onInteractionStarted: scroll.cancelFlick()
            onValueChanged: {
                if (Math.abs(scroll.contentY - value) > 0.5)
                    scroll.contentY = value
            }
        }
    }

    component DescriptionLabel: Ui.ScreenLabel {
        height: implicitHeight
        font: pane.labelFont(13)
        color: pane.colors["control.foreground.disabled"]
        backgroundColor: pane.surface
        elide: Qt.ElideRight
        originRoot: pane.originRoot
        rootOrigin: pane.rootOrigin
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    component ActionButton: Ui.ThemedTextButton {
        colors: pane.colors
        font: pane.controlFont
        originRoot: pane.originRoot
        rootOrigin: pane.rootOrigin
        underlyingColor: pane.surface
        underlay: fill
        implicitWidth: contentItem.implicitWidth + 24
        outlined: false
    }

    component TextCard: Item {
        id: card
        required property string title
        required property string text
        required property bool rich
        readonly property color fill: pane.colors["surface.panel"]
        // Keep the native-font raster for small labels. Tall text and backgrounds
        // use scene-graph primitives so a long document needs no oversized texture.
        readonly property bool useQuickText: rich || plain.implicitHeight > 512
        height: panel.y + panel.height

        Ui.ScreenLabel {
            id: heading
            x: 10
            width: parent.width - 20
            height: implicitHeight
            text: card.title
            font: pane.labelFont(15)
            color: pane.colors["text.secondary"]
            backgroundColor: pane.surface
            originRoot: pane.originRoot
            rootOrigin: pane.rootOrigin
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Item {
            id: panel
            y: heading.height + 6
            width: parent.width
            height: 32 + (card.useQuickText ? quickText.height : plain.height)
            Ui.ScreenControlShape {
                anchors.fill: parent
                visible: panel.height <= 1024
                fill: card.fill
                radius: 8
                originRoot: pane.originRoot
                rootOrigin: pane.rootOrigin
            }
            Rectangle {
                anchors.fill: parent
                visible: panel.height > 1024
                color: card.fill
                radius: 8
                antialiasing: true
            }
            Ui.ScreenLabel {
                id: plain
                x: 16
                y: 16
                width: parent.width - 32
                height: card.useQuickText ? 0 : implicitHeight
                visible: !card.useQuickText
                text: card.rich ? "" : card.text
                wrap: true
                verticalAlignment: Qt.AlignTop
                font: pane.controlFont
                color: pane.colors["text.primary"]
                backgroundColor: card.fill
                originRoot: pane.originRoot
                rootOrigin: pane.rootOrigin
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Text {
                id: quickText
                x: 16
                y: 16
                width: parent.width - 32
                height: card.useQuickText ? implicitHeight : 0
                visible: card.useQuickText
                text: card.useQuickText ? card.text : ""
                textFormat: card.rich ? Text.RichText : Text.PlainText
                renderType: Text.NativeRendering
                wrapMode: Text.WordWrap
                font: pane.controlFont
                color: pane.colors["text.primary"]
            }
        }
    }
}
