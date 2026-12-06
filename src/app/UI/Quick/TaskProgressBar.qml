pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Basic.ProgressBar {
    id: bar
    required property QtObject appearance
    property Item originRoot: bar
    property point range: Qt.point(0, 100)
    property real progressValue: 0
    property int taskStatus: 0
    readonly property color statusColor: colors[taskStatus === 2 ? "status.error"
                                                 : taskStatus === 1 ? "status.warning"
                                                                    : "accent.default"]
    readonly property var colors: appearance.colors
    property point rootOrigin: Qt.point(0, 0)
    property real paintedPosition: 0
    property real busyTime: 0
    property bool motionReady: false

    from: range.x
    to: range.y
    value: progressValue
    implicitHeight: 4
    padding: 0
    contentItem: null
    background: null
    Accessible.role: Accessible.ProgressBar

    function updatePaintedPosition() {
        motion.stop()
        if (!appearance.motionDuration || paintedPosition === position) {
            paintedPosition = position
            return
        }
        motion.from = paintedPosition
        motion.to = position
        motion.duration = appearance.motionDuration
        motion.start()
    }

    Component.onCompleted: {
        paintedPosition = position
        motionReady = true
    }
    onPositionChanged: if (motionReady) updatePaintedPosition()
    Connections {
        target: bar.appearance
        function onMotionChanged() {
            if (motion.running)
                bar.updatePaintedPosition()
        }
    }
    NumberAnimation {
        id: motion
        target: bar
        property: "paintedPosition"
        easing.type: Easing.OutQuart
    }

    NumberAnimation on busyTime {
        running: bar.indeterminate && bar.visible && bar.appearance.presented
        // The motion and length complete a joint cycle after 20 seconds.
        from: 0
        to: 20
        duration: 20000
        loops: Animation.Infinite
    }

    ScreenProgressRaster {
        readonly property point offset: Geometry.screenOrigin(bar, bar.originRoot, bar.rootOrigin)
        readonly property point snap: Geometry.snapOffset(
                                          Qt.point(offset.x - 1, offset.y - 1),
                                          bar.rootOrigin, Screen.devicePixelRatio)
        x: -1 + snap.x
        y: -1 + snap.y
        width: bar.width + 2
        height: bar.height + 2
        pixelOffset: Geometry.paintOffset(bar.rootOrigin, snap, Screen.devicePixelRatio)
        progress: bar.paintedPosition
        indeterminateTime: bar.indeterminate ? bar.busyTime : -1
        track: bar.colors["control.foreground.disabled"]
        total: bar.statusColor
        secondary: bar.taskStatus === 0 ? bar.colors["accent.hover"] : bar.statusColor
        currentTask: bar.taskStatus === 0 ? bar.colors["status.info"] : bar.statusColor
    }
}
