pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: host
    required property QtObject presenter
    required property QtObject sourceMenu
    required property font menuFont

    function openAt(position) {
        popup.rebuild()
        popup.openAt(host, position)
    }
    function closePopup() { popup.close() }

    ApplicationMenuPopup {
        id: popup
        strip: host
        presenter: host.presenter
        sourceMenu: host.sourceMenu
    }
}
