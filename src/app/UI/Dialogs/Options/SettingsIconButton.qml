pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import "qrc:/ui" as Controls

SettingsButton {
    id: button
    required property string glyph
    required property string label
    flat: true
    width: 28
    height: 28
    Accessible.name: label
    Controls.HoverToolTip {
        text: button.label
        pressed: button.down
    }
    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: 16
            height: 16
            source: Icons.source(button.glyph,
                    button.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled,
                    Screen.devicePixelRatio)
        }
    }
}
