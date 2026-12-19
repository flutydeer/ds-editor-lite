pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

LevelMeterItem {
    id: meter
    property color dimmedColor: Theme.meterDimmed
    property bool showValueWhenHover: true
    readonly property real spacing: 1
    readonly property real barTop: padding + clipIndicatorLength + spacing
    readonly property real barHeight: Math.max(0, height - barTop - padding)
    // Gradient stops run from the top. Peak markers use linear gain from the bottom.
    readonly property real warningStop: 0.501187 // -6 dB gain used as a gradient offset
    readonly property real minimumPeakGain: 0.01 // -40 dBFS

    component Channel: Item {
        id: channel
        required property real level
        required property real peak
        required property bool clipped
        width: Math.max(0, (meter.width - meter.padding * 2 - meter.spacing) / 2)
        height: meter.height
        visible: meter.barHeight > 0

        Rectangle {
            y: meter.padding
            width: channel.width
            height: meter.clipIndicatorLength
            color: channel.clipped ? Theme.meterClipped : meter.dimmedColor
        }
        Rectangle {
            id: scale
            y: meter.barTop
            width: channel.width
            height: meter.barHeight
            color: channel.level > 1 ? Theme.meterClipped : meter.dimmedColor
            Item {
                anchors.bottom: parent.bottom
                width: scale.width
                height: scale.height * channel.level
                visible: channel.level > 0 && channel.level <= 1
                clip: true
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: scale.width
                    height: scale.height
                    gradient: Gradient {
                        GradientStop { position: 0; color: Theme.meterCritical }
                        GradientStop { position: meter.warningStop; color: Theme.meterWarning }
                        GradientStop { position: 1; color: Theme.meterSafe }
                    }
                }
            }
            PixelAlignedRect {
                visible: channel.peak >= meter.minimumPeakGain
                y: (1 - Math.min(1, channel.peak)) * scale.height
                width: scale.width
                height: 1
                edge: Qt.TopEdge
                color: Theme.meterPeakHold
            }
        }
    }
    Channel {
        x: meter.padding
        level: meter.viewModel?.levelL ?? 0
        peak: meter.viewModel?.displayedPeakL ?? 0
        clipped: meter.viewModel?.clippedL ?? false
    }
    Channel {
        x: meter.width - width - meter.padding
        level: meter.viewModel?.levelR ?? 0
        peak: meter.viewModel?.displayedPeakR ?? 0
        clipped: meter.viewModel?.clippedR ?? false
    }
    TapHandler {
        onPressedChanged: if (pressed && point.position.y <= meter.padding + meter.clipIndicatorLength)
            meter.clipResetRequested()
    }
    HoverHandler {
        id: hover
        enabled: meter.showValueWhenHover
    }
    Rectangle {
        readonly property real cursorY: hover.point.position.y
        visible: hover.hovered && meter.barHeight > 0 && cursorY >= meter.barTop
                 && cursorY <= meter.barTop + meter.barHeight
        y: cursorY - height
        width: meter.width
        height: value.implicitHeight
        color: Theme.meterReadoutBack
        ThemedLabel {
            id: value
            anchors.centerIn: parent
            color: Theme.meterReadout
            text: parent.visible ? meter.gainText(1 - (parent.cursorY - meter.barTop) / meter.barHeight) : ""
        }
        PixelAlignedRect {
            anchors.bottom: parent.bottom
            edge: Qt.BottomEdge
            width: parent.width
            height: 1
            color: Theme.meterReadout
        }
    }
}
