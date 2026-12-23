pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

FocusScope {
    id: form
    objectName: "midiBatchImportForm"
    required property var controller
    required property QtObject dialog

    readonly property int bodyPadding: 16
    // QuickFormPage adds 12 px above the form and 12 px above the footer.
    readonly property int bodyTop: 4
    readonly property int bodyBottom: 4
    readonly property real minimumContentWidth: 300
    readonly property real minimumContentHeight: bodyTop + settings.height + bodyBottom

    implicitWidth: 326
    implicitHeight: minimumContentHeight

    Component.onCompleted: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)
    onMinimumContentHeightChanged: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)

    Item {
        id: body
        x: form.bodyPadding
        y: form.bodyTop
        width: form.width - 2 * form.bodyPadding
        height: settings.height
    }

    Column {
        id: settings
        parent: body
        width: parent.width
        spacing: 12

        MidiReadSettingsCard {
            width: parent.width
            controller: form.controller
            dialog: form.dialog
            showChannelSeparation: false
        }
        ImportTimelineSettingsCard {
            width: parent.width
            controller: form.controller
            dialog: form.dialog
        }
    }
}
