pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: host
    required property QtObject presenter
    required property QtObject sourceMenu
    required property font menuFont

    Connections {
        target: host.presenter
        function onOpenRequested(position) {
            popup.rebuild()
            popup.openAt(host, position)
        }
        function onCloseRequested() { popup.close() }
    }

    ApplicationMenuPopup {
        id: popup
        strip: host
        presenter: host.presenter
        sourceMenu: host.sourceMenu
    }
}
