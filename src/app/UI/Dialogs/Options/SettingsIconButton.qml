pragma ComponentBehavior: Bound
import QtQuick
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
    contentItem: Controls.EditorIcon {
        glyph: button.glyph
        tint: button.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
    }
}
