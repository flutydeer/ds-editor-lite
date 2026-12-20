pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

Item {
    id: pane
    required property QtObject controller
    required property font controlFont
    readonly property color surface: Theme.surfaceWindow
    readonly property var selectedPackage: controller.packageDetails
    readonly property bool hasPackage: controller.currentPackageRow >= 0
    readonly property real minimumWidth: Math.max(240, actions.implicitWidth + 152)

    function labelFont(pixels) { return UiMetrics.labelFont(controlFont, pixels) }

    Rectangle { anchors.fill: parent; color: pane.surface }

    Ui.ThemedLabel {
        objectName: "packageDetailsPlaceholder"
        x: 12
        width: parent.width - 24
        height: parent.height
        visible: !pane.hasPackage
        text: qsTranslate("PackageManagerDialog", "Select a package to view details")
        font: pane.controlFont
        horizontalAlignment: Qt.AlignHCenter
        color: Theme.controlForegroundDisabled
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

                Ui.ThemedLabel {
                    objectName: "packageId"
                    width: parent.width
                    height: implicitHeight
                    text: pane.selectedPackage.id
                    font: pane.labelFont(UiMetrics.titlePixels)
                    color: Theme.textEmphasis
                    elide: Qt.ElideRight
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
                        text: pane.selectedPackage.vendor
                    }
                    DescriptionLabel {
                        id: version
                        objectName: "packageVersion"
                        x: vendor.width + 16
                        width: implicitWidth
                        text: pane.selectedPackage.version
                    }
                }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: 28
                y: Math.floor((parent.height - height) / 2)
                spacing: 8
                ActionButton {
                    objectName: "openPackageWebsite"
                    visible: pane.selectedPackage.websiteAvailable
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
            PixelAlignedRect {
                edge: Qt.BottomEdge
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.borderSubtle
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

            Column {
                id: cards
                x: 21
                y: 21
                width: scroll.width - 2 * x
                spacing: UiMetrics.sectionSpacing
                TextCard {
                    objectName: "packageDescription"
                    width: parent.width
                    title: qsTranslate("DescriptionCard", "Description")
                    text: pane.selectedPackage.description
                    rich: pane.selectedPackage.descriptionRich
                }
                TextCard {
                    objectName: "packageReadme"
                    width: parent.width
                    title: qsTranslate("ReadMeCard", "ReadMe")
                    text: pane.selectedPackage.readme
                    rich: pane.selectedPackage.readmeRich
                }
            }
        }

        Ui.ViewportOverlayBar {
            viewport: scroll
        }
    }

    component DescriptionLabel: Ui.ThemedLabel {
        height: implicitHeight
        font: pane.labelFont(UiMetrics.labelPixels)
        color: Theme.controlForegroundDisabled
        elide: Qt.ElideRight
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    component ActionButton: Ui.ThemedTextButton {
        font: pane.controlFont
        outlined: false
    }

    component TextCard: Item {
        id: card
        required property string title
        required property string text
        required property bool rich
        height: panel.y + panel.height

        Ui.ThemedLabel {
            id: heading
            x: 10
            width: parent.width - 20
            height: implicitHeight
            text: card.title
            font: pane.labelFont(UiMetrics.headingPixels)
            color: Theme.textSecondary
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Rectangle {
            id: panel
            y: heading.height + 6
            width: parent.width
            height: 32 + description.implicitHeight
            color: Theme.surfacePanel
            radius: UiMetrics.panelRadius
            Ui.ThemedLabel {
                id: description
                x: 16
                y: 16
                width: parent.width - 32
                text: card.text
                textFormat: card.rich ? Text.RichText : Text.PlainText
                elide: Text.ElideNone
                wrapMode: Text.WordWrap
                font: pane.controlFont
                color: Theme.textPrimary
            }
        }
    }
}
