pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

Item {
    id: control
    required property Item form
    required property var setting
    implicitWidth: 480
    implicitHeight: Math.max(field.implicitHeight, browse.implicitHeight)
    readonly property int spacing: UiMetrics.controlSpacing
    SettingsTextField {
        id: field
        width: Math.max(0, control.width - browse.width - control.spacing)
        form: control.form
        setting: control.setting
    }
    SettingsButton {
        id: browse
        anchors.right: parent.right
        objectName: control.setting.name + "Browse"
        form: control.form
        text: qsTr("Browse")
        onClicked: control.form.controller.browse(control.setting.key)
    }
    DropArea {
        anchors.fill: parent
        onEntered: drag => drag.accepted = (drag.supportedActions & Qt.CopyAction) &&
                                             control.form.controller.droppedPaths(control.setting.key, drag.urls).length > 0
        onDropped: function(drop) {
            const paths = control.form.controller.droppedPaths(control.setting.key, drop.urls)
            if ((drop.supportedActions & Qt.CopyAction) && paths.length) {
                control.form.controller.commit(control.setting.key, paths[0])
                drop.accept(Qt.CopyAction)
            }
        }
    }
}
