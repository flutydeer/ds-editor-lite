pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: bar
    required property var colors
    required property var labels
    required property var fieldColors
    required property QtObject time
    required property QtObject tempo
    required property QtObject meter
    required property font musicFont
    required property font readoutFont
    property point windowOrigin: Qt.point(0, 0)
    readonly property alias buttons: controls
    implicitWidth: signature.x + signature.width
    implicitHeight: controls.implicitHeight
    TransportButtons {
        id: controls
        width: implicitWidth
        height: implicitHeight
        colors: bar.colors
        labels: bar.labels
        windowOrigin: bar.windowOrigin
        embedded: true
    }
    component Field: TransportReadout {
        width: implicitWidth
        height: implicitHeight
        colors: bar.fieldColors
        labelFont: bar.readoutFont
        inputFont: bar.musicFont
        originRoot: bar
        rootOrigin: bar.windowOrigin
    }
    Field {
        id: position
        objectName: "elTime"
        controller: bar.time
        caption: qsTranslate("TimePopupWidget", "Time")
        x: controls.x + controls.width + 1
        trailingCap: true
    }
    Field {
        id: beats
        objectName: "elTempo"
        controller: bar.tempo
        caption: qsTranslate("TempoPopupWidget", "Tempo")
        x: position.x + position.width + 6
        leadingCap: true
    }
    Field {
        id: signature
        objectName: "elTimeSignature"
        controller: bar.meter
        caption: qsTranslate("TimeSignaturePopupWidget", "Time Signature")
        x: beats.x + beats.width + 1
        trailingCap: true
    }
}
