pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Mixer
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    required property MixerChannel channel
    required property Item sceneRoot
    required property int number
    readonly property point rootOrigin: sceneRoot.windowOrigin
    readonly property var colors: sceneRoot.colors
    readonly property color panelColor: colors["surface.panel"]
    readonly property color readoutColor: colors["control.foreground.disabled"]
    readonly property real labelHeight: panText.implicitHeight
    readonly property real controlsWidth: width - 21
    readonly property real valueWidth: (controlsWidth - 4) / 2
    Accessible.role: Accessible.Grouping
    Accessible.name: channel ? channel.name : ""
    onYChanged: sceneRoot.channels.repositionEditor()
    onXChanged: sceneRoot.channels.repositionEditor()
    onHeightChanged: sceneRoot.channels.repositionEditor()

    component Label: ScreenLabel {
        originRoot: strip.sceneRoot
        rootOrigin: strip.rootOrigin
        font: strip.sceneRoot.controlFont
        color: strip.readoutColor
        horizontalAlignment: Qt.AlignHCenter
        backgroundColor: strip.panelColor
        elide: Qt.ElideNone
        clipGlyphs: true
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

    component ControlSurface: ScreenControlShape {
        originRoot: strip.sceneRoot
        rootOrigin: strip.rootOrigin
        fill: strip.colors["surface.sunken"]
        radius: 4
    }

    component Slider: MixerSliderItem {
        id: slider
        width: parent.width
        height: parent.height
        readonly property point origin: Geometry.screenOrigin(parent, strip.sceneRoot, strip.rootOrigin)
        readonly property point snap: Geometry.snapOffset(origin, strip.rootOrigin, Screen.devicePixelRatio)
        x: snap.x
        y: snap.y
        pixelOffset: Geometry.paintOffset(strip.rootOrigin, snap, Screen.devicePixelRatio)
        readonly property bool isPan: kind === MixerSliderItem.Pan
        readonly property color active: strip.channel ? strip.channel.activeColor : "transparent"
        trackInactiveColor: strip.colors["mix.fader.trackInactive"]
        trackActiveColor: isPan ? Qt.rgba(active.r, active.g, active.b, 64 / 255) : active
        thumbFillColor: isPan ? active : strip.colors["mix.fader.thumbFill"]
        thumbBorderColor: strip.colors["mix.fader.thumbBorder"]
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

    ScreenControlShape {
        anchors.fill: parent
        originRoot: strip.sceneRoot
        rootOrigin: strip.rootOrigin
        fill: strip.panelColor
        stroke: strip.colors["border.subtle"]
        strokeEdges: strip.channel && strip.channel.master ? Qt.LeftEdge : Qt.RightEdge
        radius: 0
    }
    Item {
        id: panArea
        x: 10; y: 12
        width: strip.controlsWidth
        height: 24
        ControlSurface { anchors.fill: parent }
        Slider { id: pan; objectName: "panSlider"; kind: MixerSliderItem.Pan }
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
        ControlSurface { anchors.fill: parent }
        Slider { id: gain; objectName: "fader"; kind: MixerSliderItem.Gain }
    }
    Item {
        id: meterArea
        x: faderArea.x + strip.valueWidth + 4; y: faderArea.y
        width: 32; height: faderArea.height
        ControlSurface { anchors.fill: parent }
        LevelMeterItem {
            id: meter
            objectName: "levelMeter"
            readonly property point origin: Geometry.screenOrigin(meterArea, strip.sceneRoot, strip.rootOrigin)
            readonly property point snap: Geometry.snapOffset(origin, strip.rootOrigin, Screen.devicePixelRatio)
            x: snap.x; y: snap.y
            width: parent.width; height: parent.height
            pixelOffset: Geometry.paintOffset(strip.rootOrigin, snap, Screen.devicePixelRatio)
            smooth: false
            inputOffset: snap
            viewModel: strip.channel ? strip.channel.levels : null
            meterFont: strip.sceneRoot.controlFont
            surfaceUnderlay: strip.colors["surface.sunken"]
            dimmedColor: strip.colors["meter.dimmed"]
            clippedColor: strip.colors["meter.clipped"]
            safeColor: strip.colors["meter.safe"]
            warnColor: strip.colors["meter.warning"]
            criticalColor: strip.colors["meter.critical"]
            currentValueColor: strip.colors["meter.readout"]
            peakHoldColor: strip.colors["meter.peakHold"]
            valueBackColor: strip.colors["meter.readoutBack"]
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
        text: strip.channel ? strip.channel.gainText(meter.peakValue) : ""
    }
    ChannelToggle {
        id: mute
        objectName: "btnMute"
        x: 10 + Math.floor((strip.controlsWidth - 64)/2); y: title.y - 8 - height
        width: 28; height: 28
        visible: strip.channel && !strip.channel.master
        originRoot: strip.sceneRoot; rootOrigin: strip.rootOrigin
        colors: strip.colors; font: strip.sceneRoot.controlFont; rowFill: strip.panelColor
        muteButton: true; active: strip.channel && strip.channel.muted
        onClicked: if (strip.channel) strip.channel.toggleMute()
    }
    ChannelToggle {
        objectName: "btnSolo"
        x: mute.x + mute.width + 8; y: mute.y
        width: 28; height: 28; visible: mute.visible
        originRoot: strip.sceneRoot; rootOrigin: strip.rootOrigin
        colors: strip.colors; font: strip.sceneRoot.controlFont; rowFill: strip.panelColor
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
        ScreenControlShape {
            anchors.fill: parent
            originRoot: strip.sceneRoot; rootOrigin: strip.rootOrigin
            fill: strip.channel ? strip.channel.indexColor : "transparent"
            squareEdges: Qt.TopEdge
        }
        Label {
            id: indexLabel
            anchors.fill: parent
            objectName: "lbIndex"
            clip: true
            backgroundColor: strip.channel ? strip.channel.indexColor : "transparent"
            color: strip.channel ? strip.channel.indexTextColor : "transparent"
            text: strip.number.toLocaleString(Qt.locale(), "f", 0)
        }
    }
}
