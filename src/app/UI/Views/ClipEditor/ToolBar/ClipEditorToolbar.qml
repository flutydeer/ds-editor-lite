pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.ClipTools

Item {
    id: strip
    anchors.fill: parent
    required property var commands
    readonly property color toolbarFill: Theme.light ? Theme.surfaceSunken : Theme.surfaceRaised
    readonly property font controlFont: ControlStyle.controlFont
    readonly property bool mirrored: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property var geometry: commands.layout
    readonly property var specs: commands.controls
    property int openedGroup: -1
    Timer {
        id: singerMenuWarmup
        interval: 400
        repeat: false
        onTriggered: strip.warmSingerMenu()
    }

    function itemAt(index) {
        return controls.itemAt(index);
    }
    function moreAt(group) {
        return groups.itemAt(group);
    }
    function closeGroup(group) {
        const anchor = moreAt(group);
        if (anchor && anchor.popup.visible)
            anchor.popup.close();
    }
    function closeAll() {
        for (let i = 0; i < controls.count; ++i) {
            const item = controls.itemAt(i);
            if (item)
                item.closeMenu();
        }
        for (let i = 0; i < groups.count; ++i)
            closeGroup(i);
    }
    function warmSingerMenu() {
        if (!strip.commands.singerAvailable) {
            // Voicebank discovery populates the menu asynchronously.
            return
        }
        for (let i = 0; i < controls.count; ++i) {
            const control = controls.itemAt(i);
            if (control && control.warmSingerMenu)
                control.warmSingerMenu();
        }
    }
    Connections {
        target: strip.commands
        function onSingerChanged() {
            if (strip.commands.singerAvailable)
                singerMenuWarmup.restart()
        }
        function onCloseRequested() {
            strip.closeAll();
        }
        function onRelocatingGroup(group) {
            for (let i = 0; i < controls.count; ++i) {
                const item = controls.itemAt(i);
                if (item && item.spec.group === group)
                    item.closeMenu();
            }
            strip.closeGroup(group);
        }
    }

    component ButtonSurface: Item {
        id: surface
        required property bool roundLeft
        required property bool roundRight
        property alias fill: face.fill
        property alias underlay: face.underlay
        property alias stroke: face.stroke

        // One button owns the gap so both edges use the same rounded thickness.
        ControlSurface {
            id: face
            width: surface.width + divider.width
            height: surface.height
            topLeftRadius: surface.roundLeft ? 4 : 0
            bottomLeftRadius: topLeftRadius
            topRightRadius: surface.roundRight ? 4 : 0
            bottomRightRadius: topRightRadius
        }
        PixelAlignedRect {
            id: divider
            visible: !surface.roundRight
            x: surface.width
            edge: Qt.RightEdge
            width: surface.roundRight ? 0 : strip.geometry.itemSpacing
            height: surface.height
            color: Theme.surfacePanel
        }
    }

    component ButtonFace: Basic.Button {
        id: button
        required property bool roundLeft
        required property bool roundRight
        required property string glyph
        required property string title
        property string detail
        property string shortcut
        property bool marked: false
        property bool toggleAction: false
        property bool unavailable: false
        property string caption
        property bool dropdown: false
        property bool nameField: false
        readonly property color backgroundInk: {
            if (unavailable)
                return Theme.controlFillDisabled;
            if (!nameField && !dropdown && down)
                return Theme.controlFillPressed;
            if (marked)
                return hovered ? Theme.selectionHoverFill : Theme.selectionFill;
            if (hovered && !nameField && !dropdown)
                return Theme.controlFillHover;
            return strip.toolbarFill;
        }
        readonly property color ink: !enabled ? Theme.iconDisabled : marked ? Theme.accentDefault : Theme.iconPrimary
        padding: 0
        horizontalPadding: 0
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        font: strip.controlFont
        Accessible.name: title
        Accessible.description: detail
        Accessible.checkable: toggleAction
        Accessible.checked: marked
        onHoveredChanged: strip.commands.showHint(button, hovered ? title : "",
                                                   hovered ? detail : "", hovered ? shortcut : "")
        onPressed: strip.commands.cancelHint(button)
        background: ButtonSurface {
            roundLeft: button.roundLeft
            roundRight: button.roundRight
            underlay: button.backgroundInk.a < 1 ? strip.toolbarFill : "transparent"
            fill: button.backgroundInk
            stroke: button.visualFocus && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast ? Theme.accentDefault : "transparent"
        }
        contentItem: Item {
            ThemedLabel {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: button.dropdown ? 28 : 8
                visible: !!button.caption
                text: button.caption
                font: button.font
                color: button.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
                elide: Qt.ElideRight
            }
            EditorIcon {
                anchors.right: parent.right
                visible: !!glyph
                width: button.dropdown ? 28 : parent.width
                height: parent.height
                glyph: button.glyph
                tint: button.dropdown ? (button.enabled ? Theme.textPrimary : Theme.controlForegroundDisabled) : button.ink
            }
        }
    }

    component OverflowGroup: Item {
        id: anchor
        required property int index
        readonly property var plan: strip.geometry.groups[index]
        property alias popup: overflowPopup
        property alias popupContent: overflowContent
        objectName: "adaptiveToolBarMoreButton"
        property int overflowGroup: index
        x: plan.box.x
        y: plan.box.y
        width: plan.box.width
        height: plan.box.height
        visible: plan.hasMore
        ButtonFace {
            id: more
            anchors.fill: parent
            roundLeft: strip.mirrored || !anchor.plan.hasInline
            roundRight: !strip.mirrored || !anchor.plan.hasInline
            glyph: "more_horizontal_24_regular"
            title: qsTranslate("ClipEditorToolBarView", "More Controls")
            onClicked: {
                if (overflowPopup.visible) {
                    overflowPopup.close();
                    return;
                }
                if (strip.openedGroup >= 0)
                    strip.closeGroup(strip.openedGroup);
                overflowPopup.open();
            }
        }
        Basic.Popup {
            id: overflowPopup
            objectName: "adaptiveToolBarPopup"
            readonly property int overflowGroup: anchor.index
            parent: anchor
            popupType: Basic.Popup.Item
            transformOrigin: Item.TopLeft
            x: strip.mirrored ? anchor.width - width : 0
            y: anchor.height
            width: anchor.plan.popupSize.width + 2 * padding
            height: anchor.plan.popupSize.height + 2 * padding
            padding: 5
            margins: 4
            focus: true
            closePolicy: Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutsideParent
            onAboutToShow: y = strip.commands.overflowPopupOffset(anchor, height, margins)
            contentItem: FocusScope {
                id: overflowContent
                focus: true
                Window.onWindowChanged: strip.commands.ownPopup(overflowContent)
                Keys.onEscapePressed: event => {
                    overflowPopup.close()
                    event.accepted = true
                }
            }
            background: PopupSurface {
                popup: overflowPopup
            }
            enter: Transition {
                NumberAnimation {
                    property: "opacity"; from: 0; to: 1
                    duration: Math.round(100 * PopupWindowStyle.motionScale)
                    easing.type: Easing.OutCubic
                }
            }
            onOpened: {
                strip.openedGroup = anchor.index;
                strip.commands.ownPopup(overflowContent);
                for (let i = 0; i < controls.count; ++i) {
                    const item = controls.itemAt(i);
                    if (item && item.spec.group === anchor.index && item.overflow && item.enabled) {
                        item.focusControl();
                        break;
                    }
                }
            }
            onClosed: {
                if (strip.openedGroup === anchor.index)
                    strip.openedGroup = -1;
            }
        }
    }
    Repeater {
        id: groups
        model: strip.geometry.groups.length
        delegate: OverflowGroup {}
    }
    Repeater {
        id: controls
        // Each control resolves its overflow parent at construction.
        model: groups.count === strip.geometry.groups.length ? strip.specs.length : 0
        Item {
            id: cell
            required property int index
            readonly property var spec: strip.specs[index]
            readonly property var placement: strip.geometry.cells[index]
            readonly property bool overflow: placement.overflow
            readonly property Item group: strip.moreAt(spec.group)
            readonly property bool singingTool: spec.kind === ClipTools.Tool
            readonly property bool isName: spec.kind === ClipTools.Name
            readonly property bool isSinger: spec.kind === ClipTools.Singer
            readonly property bool isQuantize: spec.kind === ClipTools.Quantize
            readonly property bool isPage: spec.kind === ClipTools.PageTurn
            readonly property bool checked: singingTool ? strip.commands.mode === spec.mode : isPage && strip.commands.pageTurning
            readonly property string text: isName ? strip.commands.clipName : isSinger ? strip.commands.singerLabel : isQuantize && quantLoader.item ? quantLoader.item.displayText : ""
            objectName: spec.name
            parent: overflow && group ? group.popupContent : strip
            visible: placement.applicable && (!overflow || (group && group.popup.visible))
            enabled: placement.applicable && (!isSinger || strip.commands.singerAvailable)
            x: placement.box.x
            y: placement.box.y
            width: placement.box.width
            height: placement.box.height

            function focusControl() {
                if (isQuantize && quantLoader.item)
                    quantLoader.item.forceActiveFocus(Qt.PopupFocusReason);
                else if (faceLoader.item)
                    faceLoader.item.forceActiveFocus(Qt.PopupFocusReason);
            }
            function closeMenu() {
                if (singerLoader.item && singerLoader.item.visible)
                    singerLoader.item.close();
                if (quantLoader.item && quantLoader.item.popup.visible)
                    quantLoader.item.popup.close();
            }
            function openSinger() {
                if (!singerLoader.item)
                    return;
                singerLoader.item.setEntries(strip.commands.singerEntries());
                singerLoader.item.openBelow(cell);
            }
            function warmSingerMenu() {
                if (isSinger && singerLoader.item && !singerLoader.item.visible)
                    singerLoader.item.setEntries(strip.commands.singerEntries());
            }
            Loader {
                id: faceLoader
                anchors.fill: parent
                active: !cell.isQuantize
                sourceComponent: ButtonFace {
                    id: face
                    title: cell.isSinger ? cell.text : cell.spec.title
                    shortcut: cell.spec.key
                    detail: cell.spec.description
                    roundLeft: cell.placement.roundLeft
                    roundRight: cell.placement.roundRight
                    glyph: cell.isSinger ? "chevron_down_16_regular" : cell.spec.glyph
                    caption: cell.text
                    dropdown: cell.isSinger
                    nameField: cell.isName
                    marked: cell.checked
                    unavailable: cell.isPage && !strip.commands.pageTurnAvailable
                    toggleAction: cell.singingTool || cell.isPage
                    Accessible.name: cell.spec.title
                    Accessible.description: cell.isSinger || cell.isName ? cell.text : cell.spec.description
                    Accessible.role: cell.isName ? Accessible.EditableText : cell.isSinger ? Accessible.ComboBox : Accessible.Button
                    Accessible.onPressAction: {
                        if (cell.isName)
                            strip.commands.rename(cell, cell.placement.roundLeft, cell.placement.roundRight);
                        else if (cell.isSinger)
                            cell.openSinger();
                        else
                            strip.commands.activate(cell.index);
                    }
                    onClicked: {
                        if (cell.isSinger)
                            cell.openSinger();
                        else if (!cell.isName)
                            strip.commands.activate(cell.index);
                    }
                    onDoubleClicked: if (cell.isName)
                        strip.commands.rename(cell, cell.placement.roundLeft, cell.placement.roundRight)
                    Keys.onReturnPressed: event => {
                        if (cell.isName)
                            strip.commands.rename(cell, cell.placement.roundLeft, cell.placement.roundRight);
                        else if (cell.isSinger)
                            cell.openSinger();
                        else
                            strip.commands.activate(cell.index);
                    }
                }
            }
            Loader {
                id: singerLoader
                active: cell.isSinger
                onLoaded: if (cell.isSinger)
                    singerMenuWarmup.restart()
                sourceComponent: QuickActionMenu {
                    id: singerPopup
                    parent: cell
                    controlFont: strip.controlFont
                    accessibleTitle: cell.spec.title
                    containingPopup: cell.overflow && cell.group ? cell.group.popup : null
                    onOpened: strip.commands.ownPopup(contentItem)
                }
            }
            Loader {
                id: quantLoader
                anchors.fill: parent
                active: cell.isQuantize
                sourceComponent: ThemedChoice {
                    id: quant
                    model: strip.commands.quantizes
                    currentIndex: strip.commands.quantizeIndex
                    font: strip.controlFont
                    popupType: Basic.Popup.Item
                    wheelEnabled: true
                    leftPadding: 12
                    rightPadding: 28
                    Accessible.name: cell.spec.title
                    onActivated: index => strip.commands.chooseQuantize(index)
                    onHoveredChanged: if (cell.isQuantize)
                        strip.commands.showHint(quant, hovered ? cell.spec.title : "", "", "")
                    background: ButtonSurface {
                        roundLeft: cell.placement.roundLeft
                        roundRight: cell.placement.roundRight
                        fill: strip.toolbarFill
                    }
                    contentItem: ThemedLabel {
                        text: quant.displayText
                        font: strip.controlFont
                        color: Theme.textPrimary
                    }
                    indicator: EditorIcon {
                        x: quant.width - 22
                        y: (quant.height - 16) / 2
                        width: 16
                        height: 16
                        glyph: "chevron_down_16_regular"
                        tint: Theme.textPrimary
                    }
                }
            }
        }
    }
}
