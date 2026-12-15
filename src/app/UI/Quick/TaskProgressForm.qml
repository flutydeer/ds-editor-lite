pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: form
    required property QtObject dialog
    required property QtObject appearance
    implicitHeight: bar.implicitHeight
    TaskProgressBar {
        id: bar
        objectName: "taskProgressBar"
        y: Math.floor((parent.height - height) / 2)
        width: parent.width
        height: implicitHeight
        motionDuration: form.appearance.motionDuration
        presented: form.appearance.presented
        range: form.dialog.progressRange
        progressValue: form.dialog.progressValue
        indeterminate: form.dialog.indeterminate
        taskStatus: form.dialog.taskStatus
    }
}
