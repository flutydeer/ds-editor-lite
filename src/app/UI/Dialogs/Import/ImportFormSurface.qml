pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

FocusScope {
    id: surface
    required property var controller
    required property QtObject dialog
    required property Component primaryComponent
    required property Component settingsComponent

    readonly property font controlFont: ControlStyle.controlFont
    readonly property bool busy: controller.busy === true
    readonly property int selectedCount: controller.selectedTrackCount
    readonly property bool showWarning: !busy && selectedCount === 0
    readonly property int bodyPadding: 16
    // QuickFormPage adds 12 px above the form and 12 px above the footer.
    readonly property int bodyTop: 4
    readonly property int bodyBottom: 4
    readonly property int columnGap: 16
    readonly property int rightColumnWidth: 294
    readonly property int warningGap: 10
    readonly property real minimumContentWidth: 760
    readonly property real warningAreaHeight: showWarning ? warningGap + warningBar.height : 0
    readonly property real settingsHeight: settingsLoader.item ? settingsLoader.item.height : 0
    readonly property real minimumBodyHeight: Math.max(settingsHeight,
        primaryLoader.item ? primaryLoader.item.minimumHeight : 0)
    readonly property real preferredBodyHeight: Math.max(settingsHeight,
        primaryLoader.item ? primaryLoader.item.preferredHeight : 0)
    readonly property real minimumContentHeight: bodyTop + minimumBodyHeight + bodyBottom + warningAreaHeight
    readonly property real preferredContentHeight: bodyTop + preferredBodyHeight + bodyBottom + warningAreaHeight

    implicitWidth: 900
    implicitHeight: preferredContentHeight

    Component.onCompleted: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)
    onMinimumContentHeightChanged: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)

    Item {
        id: body
        x: surface.bodyPadding
        y: surface.bodyTop
        width: surface.width - 2 * surface.bodyPadding
        height: Math.max(surface.minimumBodyHeight,
            surface.height - surface.bodyTop - surface.bodyBottom - surface.warningAreaHeight)

        Item {
            id: primarySlot
            width: Math.max(0, body.width - surface.rightColumnWidth - surface.columnGap)
            height: body.height

            Loader {
                id: primaryLoader
                anchors.fill: parent
                sourceComponent: surface.primaryComponent
            }
        }

        Column {
            id: settingsColumn
            x: body.width - width
            width: surface.rightColumnWidth
            spacing: 12

            Loader {
                id: settingsLoader
                width: parent.width
                sourceComponent: surface.settingsComponent
            }
        }
    }

    ControlSurface {
        id: warningBar
        objectName: "projectImportWarning"
        visible: surface.showWarning
        x: surface.bodyPadding
        y: body.y + body.height + surface.warningGap
        width: surface.width - 2 * surface.bodyPadding
        height: Math.max(34, warningText.implicitHeight + 16)
        radius: UiMetrics.panelRadius
        fill: Theme.statusWarningSurface
        stroke: Theme.statusWarningBorder

        EditorIcon {
            x: 12
            y: 9
            glyph: "warning_16_filled"
            tint: Theme.statusWarning
        }
        ThemedLabel {
            id: warningText
            objectName: "projectImportWarningText"
            x: 36
            y: 8
            width: Math.max(0, parent.width - x - 12)
            text: qsTranslate("ImportDialog", "Select at least one track to import.")
            font: surface.controlFont
            color: Theme.statusWarningText
            wrapMode: Text.WordWrap
        }
    }
}
