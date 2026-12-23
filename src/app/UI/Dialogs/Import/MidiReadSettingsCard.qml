pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

ImportSettingsCard {
    id: card
    required property var controller
    required property QtObject dialog
    property bool showChannelSeparation: true

    title: qsTranslate("ImportDialog", "Reading and Parsing")

    ImportSettingRow {
        title: qsTranslate("ImportDialog", "Encoding")
        showDivider: card.showChannelSeparation
        ThemedChoice {
            id: encoding
            objectName: "projectImportEncoding"
            width: 174
            font: ControlStyle.controlFont
            model: card.controller.codecOptions
            currentIndex: card.controller.selectedCodecIndex
            onActivated: index => card.controller.selectCodec(index)
            wheelEnabled: true
            maximumPopupHeight: Math.min(360, spaceForPopup)
            Accessible.name: qsTranslate("ImportDialog", "Encoding")
            Keys.onPressed: event => {
                if (popup.visible || (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter))
                    return
                event.accepted = true
                card.dialog.triggerDefaultCommand()
            }
        }
    }
    Loader {
        active: card.showChannelSeparation
        visible: active
        sourceComponent: Component {
            ImportSettingRow {
                width: card.width
                title: qsTranslate("ImportDialog", "Separate MIDI channels")
                description: qsTranslate("ImportDialog",
                                         "Treat each channel as a separate track. Changing this re-reads the MIDI.")
                showDivider: false
                ThemedSwitch {
                    objectName: "projectImportSeparateChannels"
                    animationScale: card.dialog.motionScale
                    checked: card.controller.separateMidiChannels
                    Accessible.name: qsTranslate("ImportDialog", "Separate MIDI channels")
                    onClicked: card.controller.separateMidiChannels = checked
                }
            }
        }
    }
}
