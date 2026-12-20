pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Controls

SettingsButton {
    id: button
    required property string glyph
    required property string label
    flat: true
    width: UiMetrics.controlHeight
    height: UiMetrics.controlHeight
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
