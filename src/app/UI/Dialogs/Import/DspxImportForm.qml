pragma ComponentBehavior: Bound
import QtQuick

ImportFormSurface {
    id: form
    objectName: "dspxImportForm"

    primaryComponent: Component {
        ImportTrackCard {
            anchors.fill: parent
            controller: form.controller
            busy: form.busy
            showLyrics: false
        }
    }
    settingsComponent: Component {
        Column {
            width: form.rightColumnWidth
            spacing: 12

            ImportTimelineSettingsCard {
                width: parent.width
                controller: form.controller
                dialog: form.dialog
            }
        }
    }
}
