pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: host
    required property QtObject presenter
    readonly property font menuFont: Qt.application.font

    Connections {
        target: host.presenter
        function onOpenRequested(source, position) {
            popup.sourceMenu = source
            popup.rebuild()
            popup.openAt(host, position)
        }
        function onCloseRequested() { popup.close() }
    }

    ApplicationMenuPopup {
        id: popup
        strip: host
        presenter: host.presenter
        sourceMenu: null
    }
}
