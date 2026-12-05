pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: form
    required property QtObject appearance
    property point rootOrigin
    readonly property alias progressBar: bar
    implicitHeight: bar.implicitHeight
    TaskProgressBar {
        id: bar
        objectName: "taskProgressBar"
        y: Math.floor((parent.height - height) / 2)
        width: parent.width
        height: implicitHeight
        appearance: form.appearance
        originRoot: form
        rootOrigin: form.rootOrigin
        indeterminate: true
    }
}
