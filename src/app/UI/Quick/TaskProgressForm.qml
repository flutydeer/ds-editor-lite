pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: form
    required property QtObject dialog
    required property QtObject appearance
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    implicitHeight: bar.implicitHeight
    TaskProgressBar {
        id: bar
        objectName: "taskProgressBar"
        y: Math.floor((parent.height - height) / 2)
        width: parent.width
        height: implicitHeight
        motionDuration: form.appearance.motionDuration
        presented: form.appearance.presented
        originRoot: form
        rootOrigin: form.rootOrigin
        range: form.dialog.progressRange
        progressValue: form.dialog.progressValue
        indeterminate: form.dialog.indeterminate
        taskStatus: form.dialog.taskStatus
    }
}
