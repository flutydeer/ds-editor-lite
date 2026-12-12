pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import DsEditor.Parameters 1.0

ParameterValueAxis {
    id: axis
    panelColor: Theme.surfacePanel
    textColor: Theme.controlForegroundDisabled
    labelFont: ScreenControlStyle.controlFont

    component ValueLabel: Item {
        x: 4
        width: axis.width - 8
        height: axis.labelHeight
        Accessible.role: Accessible.StaticText
    }

    ValueLabel {
        anchors.top: parent.top
        Accessible.name: axis.upperValue
    }
    ValueLabel {
        anchors.bottom: parent.bottom
        Accessible.name: axis.lowerValue
    }
}
