pragma Singleton
import QtQuick

QtObject {
    readonly property int controlHeight: 28
    readonly property int compactHeight: 24
    readonly property int iconSize: 16
    readonly property int gripWidth: controlHeight
    readonly property int scrollbarExtent: 16

    readonly property int fieldRadius: 4
    readonly property int itemRadius: 6
    readonly property int panelRadius: 8
    readonly property int tightSpacing: 4
    readonly property int controlSpacing: 6
    readonly property int rowPadding: 8
    readonly property int cardPadding: 10
    readonly property int sectionSpacing: 12
    readonly property int pagePadding: 16

    readonly property int unitPixels: 11
    readonly property int captionPixels: 12
    readonly property int labelPixels: 13
    readonly property int emphasisPixels: 14
    readonly property int headingPixels: 15
    readonly property int symbolPixels: 16
    readonly property int readoutPixels: 18
    readonly property int titlePixels: 24

    readonly property real segmentNamePoints: 9
    readonly property real segmentValuePoints: 8.5
    readonly property real ruleTextPoints: 9

    function labelFont(base: font, pixels: int): font {
        return Qt.font({family: base.family, pixelSize: pixels, weight: base.weight,
                        italic: base.italic})
    }
}
