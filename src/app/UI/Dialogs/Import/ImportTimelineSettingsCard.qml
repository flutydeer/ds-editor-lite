pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

ImportSettingsCard {
    id: card
    required property var controller
    required property QtObject dialog

    title: qsTranslate("ImportDialog", "Written to Project")

    ImportSettingRow {
        title: qsTranslate("ImportDialog", "Import tempo")
        ThemedSwitch {
            objectName: "projectImportTempo"
            animationScale: card.dialog.motionScale
            checked: card.controller.importTempo
            Accessible.name: qsTranslate("ImportDialog", "Import tempo")
            onClicked: card.controller.importTempo = checked
        }
    }
    ImportSettingRow {
        title: qsTranslate("ImportDialog", "Import time signature")
        showDivider: false
        ThemedSwitch {
            objectName: "projectImportTimeSignature"
            animationScale: card.dialog.motionScale
            checked: card.controller.importTimeSignature
            Accessible.name: qsTranslate("ImportDialog", "Import time signature")
            onClicked: card.controller.importTimeSignature = checked
        }
    }
}
