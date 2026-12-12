pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Basic.ProgressBar {
    id: bar
    required property int motionDuration
    property bool presented: true
    property Item originRoot: bar
    property point range: Qt.point(0, 100)
    property real progressValue: 0
    property int taskStatus: ScreenProgressRaster.Normal
    readonly property color statusColor: taskStatus === ScreenProgressRaster.Error ? Theme.statusError
                                                 : taskStatus === ScreenProgressRaster.Warning ? Theme.statusWarning
                                                                    : Theme.accentDefault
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
        track: Theme.controlForegroundDisabled
        total: bar.statusColor
        secondary: bar.taskStatus === ScreenProgressRaster.Normal ? Theme.accentHover : bar.statusColor
        currentTask: bar.taskStatus === ScreenProgressRaster.Normal ? Theme.statusInfo : bar.statusColor
    }
}
