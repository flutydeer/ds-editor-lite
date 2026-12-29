pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme

Item {
    id: preview
    property var colors: ({})
    readonly property color windowColor: colors.window ?? Theme.surfaceWindow
    readonly property color panelColor: colors.panel ?? Theme.surfacePanel
    readonly property color primaryColor: colors.primary ?? Theme.textPrimary
    readonly property color secondaryColor: colors.secondary ?? Theme.textSecondary
    readonly property color accentColor: colors.accent ?? Theme.accentDefault
    readonly property color listSelectionColor: colors.listSelection ?? Theme.listSelectionFill
    readonly property color listForegroundColor:
        colors.listForeground ?? Theme.listSelectionForeground
    readonly property color switchOnColor: colors.switchOn ?? Theme.switchTrackOn
    readonly property color switchThumbColor: colors.switchThumb ?? Theme.switchThumbOn
    readonly property color primaryFillColor: colors.primaryFill ?? Theme.buttonPrimaryFill
    readonly property color borderColor: colors.border ?? Theme.controlBorderDefault
    implicitWidth: 160
    implicitHeight: 100
    clip: true

    Rectangle {
        anchors.fill: parent
        radius: 8
        color: preview.windowColor
        border.width: 1
        border.color: preview.borderColor
    }
    Rectangle {
        x: 1
        y: 12
        width: 158
        height: 1
        color: preview.borderColor
    }
    Row {
        x: 9
        y: 5
        spacing: 2
        Repeater {
            model: 3
            Rectangle {
                width: 4
                height: 4
                radius: 2
                color: preview.secondaryColor
                opacity: 0.65
            }
        }
    }
    Rectangle {
        x: 33
        y: 6
        width: 20
        height: 2
        radius: 2
        color: preview.secondaryColor
        opacity: 0.55
    }

    Rectangle {
        x: 1
        y: 13
        width: 40
        height: 86
        bottomLeftRadius: 7
        color: preview.panelColor
    }
    Rectangle {
        x: 40
        y: 13
        width: 1
        height: 86
        color: preview.borderColor
    }
    Repeater {
        model: 4
        delegate: Item {
            id: nav
            required property int index
            x: 5
            y: 21 + index * 16
            width: 31
            height: 12
            Rectangle {
                anchors.fill: parent
                radius: 2
                visible: nav.index === 0
                color: preview.listSelectionColor
            }
            Rectangle {
                x: 4
                y: 4
                width: 4
                height: 4
                radius: 2
                color: nav.index === 0 ? preview.listForegroundColor
                                       : preview.secondaryColor
                opacity: 0.75
            }
            Rectangle {
                x: 12
                y: 5
                width: nav.index === 1 ? 8 : nav.index === 3 ? 10 : 12
                height: 2
                radius: 2
                color: nav.index === 0 ? preview.listForegroundColor
                                       : preview.secondaryColor
                opacity: 0.62
            }
        }
    }

    Rectangle {
        x: 49
        y: 17
        width: 102
        height: 40
        radius: 4
        color: preview.panelColor
        border.width: 1
        border.color: preview.borderColor
        Rectangle {
            x: 9
            y: 9
            width: 40
            height: 4
            radius: 2
            color: preview.primaryColor
            opacity: 0.78
        }
        Rectangle {
            x: 9
            y: 17
            width: 64
            height: 2
            radius: 2
            color: preview.secondaryColor
            opacity: 0.55
        }
        Rectangle {
            x: 9
            y: 23
            width: 20
            height: 8
            radius: 2
            color: preview.primaryFillColor
        }
        Rectangle {
            x: 77
            y: 23
            width: 16
            height: 8
            radius: 4
            color: preview.switchOnColor
        }
        Rectangle {
            x: 87
            y: 25
            width: 4
            height: 4
            radius: 2
            color: preview.switchThumbColor
        }
    }
    Rectangle {
        x: 49
        y: 65
        width: 102
        height: 28
        radius: 4
        color: preview.panelColor
        border.width: 1
        border.color: preview.borderColor
        Rectangle {
            x: 9
            y: 9
            width: 32
            height: 4
            radius: 2
            color: preview.primaryColor
            opacity: 0.78
        }
        Rectangle {
            x: 9
            y: 17
            width: 48
            height: 2
            radius: 2
            color: preview.secondaryColor
            opacity: 0.55
        }
        Rectangle {
            x: 85
            y: 10
            width: 8
            height: 8
            radius: 2
            color: preview.accentColor
        }
    }
}
