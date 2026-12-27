pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "Viewport.js" as Viewport

Item {
    id: bar
    required property QtObject playback
    required property QtObject time
    required property QtObject tempo
    required property QtObject meter
    required property font musicFont
    required property font readoutFont
    readonly property alias buttons: controls
    readonly property bool popupOpen: time.popupOpen || tempo.popupOpen || meter.popupOpen
    implicitWidth: signature.x + signature.width
    implicitHeight: controls.implicitHeight
    // Include the strip below the readouts in the frameless window's client area.
    Layout.fillHeight: position.extended || beats.extended || signature.extended
    TransportButtons {
        id: controls
        y: Viewport.aligned((bar.height - height) / 2, Screen.devicePixelRatio)
        width: implicitWidth
        height: implicitHeight
        playback: bar.playback
    }
    component Field: TransportReadout {
        y: controls.y
        width: implicitWidth
        height: implicitHeight
        popupOpen: bar.popupOpen
        labelFont: bar.readoutFont
        inputFont: bar.musicFont
    }
    Field {
        id: position
        objectName: "elTime"
        controller: bar.time
        caption: qsTranslate("TimecodePopup", "Time")
        x: controls.x + controls.width + 1
        trailingCap: true
    }
    Field {
        id: beats
        objectName: "elTempo"
        controller: bar.tempo
        caption: qsTranslate("TempoPopup", "Tempo")
        x: position.x + position.width + 6
        leadingCap: true
    }
    Field {
        id: signature
        objectName: "elTimeSignature"
        controller: bar.meter
        caption: qsTranslate("TimeSignaturePopup", "Time Signature")
        x: beats.x + beats.width + 1
        trailingCap: true
    }
}
