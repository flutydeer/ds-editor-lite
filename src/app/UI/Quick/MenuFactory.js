.pragma library

var actionMenuComponent = null
var applicationMenuComponent = null
var hoverTimerComponent = null

function createActionMenu(parent, properties) {
    if (!actionMenuComponent)
        actionMenuComponent = Qt.createComponent("qrc:/ui/QuickActionMenu.qml")
    return actionMenuComponent ? actionMenuComponent.createObject(parent, properties) : null
}

function createApplicationMenu(parent, properties) {
    if (!applicationMenuComponent)
        applicationMenuComponent = Qt.createComponent("qrc:/ui/ApplicationMenuPopup.qml")
    return applicationMenuComponent
        ? applicationMenuComponent.createObject(parent, properties) : null
}

function createHoverTimer(parent) {
    if (!hoverTimerComponent)
        hoverTimerComponent = Qt.createComponent("qrc:/ui/MenuHoverTimer.qml")
    return hoverTimerComponent ? hoverTimerComponent.createObject(parent) : null
}
