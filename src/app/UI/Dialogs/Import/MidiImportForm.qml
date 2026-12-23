pragma ComponentBehavior: Bound
import QtQuick

ImportFormSurface {
    id: form
    objectName: "midiImportForm"

    primaryComponent: Component {
        ImportTrackCard {
            anchors.fill: parent
            controller: form.controller
            busy: form.busy
            showLyrics: true
        }
    }
    settingsComponent: Component {
        Column {
            width: form.rightColumnWidth
            spacing: 12

            MidiReadSettingsCard {
                width: parent.width
                controller: form.controller
                dialog: form.dialog
            }
            ImportTimelineSettingsCard {
                width: parent.width
                controller: form.controller
                dialog: form.dialog
            }
        }
    }
}
