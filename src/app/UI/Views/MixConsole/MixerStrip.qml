pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Mixer
import DsEditor.Controls

Item {
    id: strip
    required property MixerChannel channel
    required property Item sceneRoot
    required property int number
    readonly property color panelColor: Theme.surfacePanel
    readonly property color readoutColor: Theme.controlForegroundDisabled
    readonly property real labelHeight: panText.implicitHeight
    readonly property real controlsWidth: width - 21
    readonly property real valueWidth: (controlsWidth - 4) / 2
    Accessible.role: Accessible.Grouping
    Accessible.name: channel ? channel.name : ""
    onYChanged: sceneRoot.channels.repositionEditor()
    onXChanged: sceneRoot.channels.repositionEditor()
    onHeightChanged: sceneRoot.channels.repositionEditor()

    component Label: ThemedLabel {
        font: strip.sceneRoot.controlFont
        color: strip.readoutColor
        horizontalAlignment: Qt.AlignHCenter
        elide: Qt.ElideNone
        clip: true
    }

    component ValueLabel: Label {
        id: field
        required property bool panValue
        Accessible.role: Accessible.EditableText
        Accessible.name: (strip.channel ? strip.channel.name + " " : "") + (panValue ? qsTranslate("ChannelView", "Pan") : qsTranslate("ChannelView", "Gain"))
        Accessible.description: text
        function edit() { strip.sceneRoot.channels.editValue(strip.channel, panValue, strip.sceneRoot, editViewport) }
        Accessible.onPressAction: edit()
        activeFocusOnTab: true
        Keys.onReturnPressed: edit()
        Keys.onEnterPressed: edit()
        MouseArea { anchors.fill: parent; onDoubleClicked: field.edit() }
        Item {
            id: editViewport
            x: -1; y: -1
            width: field.width + 1; height: field.height + 1
            clip: true
        }
    }

    component Recess: Rectangle {
        color: Theme.surfaceSunken
        radius: UiMetrics.fieldRadius
    }

    component Slider: MixerSliderItem {
        id: slider
        width: parent.width
        height: parent.height
        readonly property bool isPan: kind === MixerSliderItem.Pan
        readonly property color active: strip.channel ? strip.channel.activeColor : "transparent"
        modelValue: strip.channel ? (isPan ? strip.channel.pan : strip.channel.gain) : 0
        Accessible.role: Accessible.Slider
        Accessible.name: (strip.channel ? strip.channel.name + " " : "") + (isPan ? qsTranslate("ChannelView", "Pan") : qsTranslate("ChannelView", "Gain"))
        Accessible.onIncreaseAction: step(1)
        Accessible.onDecreaseAction: step(-1)
        onPressedChanged: if (pressed) strip.sceneRoot.stopScrolling()
        onPreviewed: newValue => {
            if (strip.channel) {
                if (isPan) strip.channel.previewPan(newValue)
                else strip.channel.previewGain(newValue)
            }
        }
        onCommitted: newValue => {
            if (strip.channel) {
                if (isPan) strip.channel.commitPan(newValue)
                else strip.channel.commitGain(newValue)
            }
        }
        onPreviewCancelled: {
            if (strip.channel) {
                if (isPan) strip.channel.previewPan(strip.channel.pan)
                else strip.channel.previewGain(strip.channel.gain)
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: strip.panelColor
        PixelAlignedRect {
            edge: strip.channel && strip.channel.master ? Qt.LeftEdge : Qt.RightEdge
            x: edge === Qt.LeftEdge ? 0 : parent.width - width
            width: 1
            height: parent.height
            color: Theme.borderSubtle
        }
    }
    Item {
        id: panArea
        x: 10; y: 12
        width: strip.controlsWidth
        height: UiMetrics.compactHeight
        Recess { anchors.fill: parent }
        Slider {
            id: pan
            objectName: "panSlider"
            kind: MixerSliderItem.Pan
            Rectangle {
                readonly property real center: pan.thumbRect.x + pan.thumbRect.width / 2
                x: Math.min(center, pan.width / 2)
                y: pan.thumbRect.y
                width: Math.abs(center - pan.width / 2)
                height: pan.thumbRect.height
                color: pan.active
                opacity: 0.25
            }
            Rectangle {
                x: pan.thumbRect.x
                y: pan.thumbRect.y
                width: pan.thumbRect.width
                height: pan.thumbRect.height
                color: pan.active
            }
        }
    }
    ValueLabel {
        id: panText
        objectName: "elPan"
        x: panArea.x; y: panArea.y + panArea.height + 2
        width: panArea.width; height: implicitHeight
        text: strip.channel ? strip.channel.panText(pan.sliderPosition) : ""
        panValue: true
    }
    Item {
        id: faderArea
        x: 10 + Math.floor((strip.valueWidth - width) / 2); y: panText.y + panText.height + 8
        width: 32; height: Math.max(0, gainText.y - 2 - y)
        Recess { anchors.fill: parent }
        Slider {
            id: gain
            objectName: "fader"
            kind: MixerSliderItem.Gain
            clip: true
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 2
                radius: 1
                y: gain.trackTop - radius
                height: gain.trackBottom - gain.trackTop + width
                color: Theme.mixFaderTrackInactive
                Rectangle {
                    width: parent.width
                    radius: parent.radius
                    anchors.bottom: parent.bottom
                    height: gain.trackBottom - (gain.thumbRect.y + gain.thumbRect.height / 2) + width
                    color: gain.active
                }
            }
            Repeater {
                model: 2
                PixelAlignedRect {
                    required property int index
                    y: gain.zeroPosition
                    x: index === 0 ? 2 : gain.width / 2 + 2
                    width: gain.width / 2 - 4
                    height: 1
                    edge: Qt.TopEdge
                    color: Theme.mixFaderTrackInactive
                }
            }
            Rectangle {
                x: gain.thumbRect.x
                y: gain.thumbRect.y
                width: gain.thumbRect.width
                height: gain.thumbRect.height
                radius: 2
                color: Theme.mixFaderThumbFill
                border.color: Theme.mixFaderThumbBorder
                border.width: 1
                PixelAlignedRect {
                    anchors.centerIn: parent
                    width: parent.width - 4
                    height: 1
                    edge: Qt.TopEdge
                    color: Theme.mixFaderTrackInactive
                }
            }
        }
    }
    Item {
        x: faderArea.x + strip.valueWidth + 4; y: faderArea.y
        width: 32; height: faderArea.height
        Recess { anchors.fill: parent }
        LevelMeter {
            objectName: "levelMeter"
            anchors.fill: parent
            viewModel: strip.channel ? strip.channel.levels : null
            onClipResetRequested: if (strip.channel) strip.channel.resetClip()
        }
    }
    ValueLabel {
        id: gainText
        objectName: "elGain"
        x: 10; y: mute.y - 8 - height
        width: strip.valueWidth; height: strip.labelHeight
        text: strip.channel ? strip.channel.gainText(gain.sliderPosition) : ""
        panValue: false
    }
    Label {
        objectName: "lbPeakLevel"
        x: gainText.x + strip.valueWidth + 4; y: gainText.y
        width: strip.valueWidth; height: strip.labelHeight
        text: strip.channel ? strip.channel.gainText(strip.channel.levels.peakValue) : ""
    }
    ChannelToggle {
        id: mute
        objectName: "btnMute"
        x: 10 + Math.floor((strip.controlsWidth - 64)/2); y: title.y - 8 - height
        width: UiMetrics.controlHeight; height: UiMetrics.controlHeight
        visible: strip.channel && !strip.channel.master
        font: strip.sceneRoot.controlFont
        muteButton: true; active: strip.channel && strip.channel.muted
        onClicked: if (strip.channel) strip.channel.toggleMute()
    }
    ChannelToggle {
        objectName: "btnSolo"
        x: mute.x + mute.width + 8; y: mute.y
        width: UiMetrics.controlHeight; height: UiMetrics.controlHeight; visible: mute.visible
        font: strip.sceneRoot.controlFont
        muteButton: false; active: strip.channel && strip.channel.solo
        onClicked: if (strip.channel) strip.channel.toggleSolo()
    }
    Label {
        id: title
        objectName: "lbTitle"
        x: 10; y: indexArea.y - 8 - height
        width: strip.controlsWidth; height: strip.labelHeight
        text: strip.channel ? strip.channel.name : ""
    }
    Item {
        id: indexArea
        y: strip.height - 1 - height
        width: strip.width - 1
        height: Math.max(20, indexLabel.implicitHeight)
        visible: strip.channel && !strip.channel.master
        ControlSurface {
            anchors.fill: parent
            fill: strip.channel ? strip.channel.indexColor : "transparent"
            topLeftRadius: 0
            topRightRadius: 0
        }
        Label {
            id: indexLabel
            anchors.fill: parent
            objectName: "lbIndex"
            clip: true
            color: strip.channel ? strip.channel.indexTextColor : "transparent"
            text: strip.number.toLocaleString(Qt.locale(), "f", 0)
        }
    }
}
