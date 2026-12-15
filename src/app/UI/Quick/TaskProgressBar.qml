pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.ProgressBar {
    id: bar
    required property int motionDuration
    property bool presented: true
    property point range: Qt.point(0, 100)
    property real progressValue: 0
    property int taskStatus: ControlStyle.Normal
    readonly property color statusColor: taskStatus === ControlStyle.Error ? Theme.statusError
        : taskStatus === ControlStyle.Warning ? Theme.statusWarning : Theme.accentDefault
    property real paintedPosition: 0
    property real busyTime: 0
    property bool motionReady: false

    from: range.x
    to: range.y
    value: progressValue
    implicitHeight: 4
    padding: 0
    Accessible.role: Accessible.ProgressBar

    function updatePaintedPosition() {
        motion.stop()
        if (!motionDuration || paintedPosition === position) {
            paintedPosition = position
            return
        }
        motion.from = paintedPosition
        motion.to = position
        motion.duration = motionDuration
        motion.start()
    }

    Component.onCompleted: {
        paintedPosition = position
        motionReady = true
    }
    onPositionChanged: if (motionReady) updatePaintedPosition()
    onMotionDurationChanged: if (motionReady && motion.running) updatePaintedPosition()
    NumberAnimation {
        id: motion
        target: bar
        property: "paintedPosition"
        easing.type: Easing.OutQuart
    }

    NumberAnimation on busyTime {
        running: bar.indeterminate && bar.visible && bar.presented
        // The motion and length complete a joint cycle after 20 seconds.
        from: 0
        to: 20
        duration: 20000
        loops: Animation.Infinite
    }

    background: Rectangle {
        radius: height / 2
        color: Theme.controlForegroundDisabled
    }
    contentItem: Item {
        id: track
        readonly property real length: Math.max(0, width - height)
        readonly property real head: bar.indeterminate ? (bar.busyTime * 0.75) % 1 : bar.paintedPosition
        readonly property real tail: bar.indeterminate
            ? head - (2 + Math.sin(bar.busyTime * 0.4 * Math.PI)) / 12 : 0
        component Segment: Rectangle {
            required property real start
            required property real end
            x: start * track.length
            width: (end - start) * track.length + height
            height: track.height
            radius: height / 2
            color: bar.statusColor
        }
        Segment { visible: end > start; start: Math.max(0, track.tail); end: track.head }
        Segment { visible: track.tail < 0; start: 1 + track.tail; end: 1 }
    }
}
