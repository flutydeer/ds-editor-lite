pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.ClipTools
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    anchors.fill: parent
    required property var commands
    required property var colors
    required property font controlFont
    readonly property point windowOrigin: Geometry.screenOrigin(strip, null, Qt.point(0, 0))
    property bool mirrored: false
    readonly property var geometry: commands.layout
    readonly property var specs: commands.controls
    property int openedGroup: -1

    function itemAt(index) {
        return controls.itemAt(index);
    }
    function moreAt(group) {
        return [metadataGroup, toolGroup, quantizeGroup, pageGroup][group];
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
        for (let i = 0; i < 4; ++i)
            closeGroup(i);
    }
    Connections {
        target: strip.commands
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

    component Shape: Item {
        id: shape
        required property Item surface
        required property bool roundLeft
        required property bool roundRight
        required property color fill
        property color underlay: "transparent"
        property color stroke: "transparent"
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property real sceneX: Geometry.screenOrigin(shape, null, Qt.point(0, 0)).x
        readonly property real leftPaintEdge: roundLeft ? 0 : gapEdge(sceneX, true)
        readonly property real rightPaintEdge: roundRight ? width : gapEdge(sceneX + width, false)

        function gapEdge(edge: real, afterGap: bool): real {
            const spacing = strip.geometry.itemSpacing
            const deviceWidth = Math.round(spacing * dpr)
            const center = (edge + (afterGap ? -spacing / 2 : spacing / 2)) * dpr
            // Snap a single center and width for both controls bordering the gap.
            return (Math.round(center - deviceWidth / 2) + (afterGap ? deviceWidth : 0)) / dpr - sceneX
        }

        ScreenControlShape {
            x: shape.leftPaintEdge
            width: Math.max(0, shape.rightPaintEdge - x)
            height: shape.height
            originRoot: shape.surface.Window.window && shape.surface.Window.window !== strip.Window.window
                        ? shape.surface.Window.window.contentItem : strip
            rootOrigin: originRoot === strip ? strip.windowOrigin : Qt.point(0, 0)
            fill: shape.fill
            underlay: shape.underlay
            stroke: shape.stroke
            radius: 4
            squareEdges: (shape.roundLeft ? 0 : Qt.LeftEdge) | (shape.roundRight ? 0 : Qt.RightEdge)
        }
    }

    component ButtonFace: Basic.Button {
        id: button
        required property Item surface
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
                return strip.colors["control.fill.disabled"];
            if (!nameField && !dropdown && down)
                return strip.colors["control.fill.pressed"];
            if (marked)
                return strip.colors[hovered ? "selection.hoverFill" : "selection.fill"];
            if (hovered && !nameField && !dropdown)
                return strip.colors["control.fill.hover"];
            return strip.colors["toolbarFill"];
        }
        readonly property color ink: strip.colors[!enabled ? "icon.disabled" : marked ? "accent.default" : "icon.primary"]
        readonly property Item rasterRoot: surface.Window.window && surface.Window.window !== strip.Window.window ? surface.Window.window.contentItem : strip
        readonly property point origin: rasterRoot === strip ? strip.windowOrigin : Qt.point(0, 0)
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
        background: Shape {
            surface: button.surface
            roundLeft: button.roundLeft
            roundRight: button.roundRight
            underlay: button.backgroundInk.a < 1 ? strip.colors["toolbarFill"] : "transparent"
            fill: button.backgroundInk
            stroke: button.visualFocus && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast ? strip.colors["accent.default"] : "transparent"
        }
        contentItem: Item {
            ScreenLabel {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: button.dropdown ? 28 : 8
                visible: !!button.caption
                text: button.caption
                font: button.font
                color: strip.colors[button.enabled ? "text.primary" : "control.foreground.disabled"]
                originRoot: Window.window ? Window.window.contentItem : null
                rootOrigin: Geometry.originOffset(button.rasterRoot, button.origin)
                alignToScenePixelCenters: true
                backgroundColor: button.backgroundInk
                elide: Qt.ElideRight
            }
            ScreenPixmapIcon {
                anchors.verticalCenter: parent.verticalCenter
                x: button.dropdown ? parent.width - 22 : (parent.width - width) / 2
                visible: !!glyph
                width: 16
                height: 16
                glyph: button.glyph
                nativeIcon: !button.dropdown
                tint: button.dropdown ? strip.colors[button.enabled ? "text.primary" : "control.foreground.disabled"] : button.ink
                originRoot: button.rasterRoot
                rootOrigin: button.origin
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
            surface: anchor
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
            popupType: Basic.Popup.Window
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
                fallbackRadius: 0
                color: strip.colors["surface.popup"]
                border.color: strip.colors["control.border.default"]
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
    OverflowGroup {
        id: metadataGroup
        index: 0
    }
    OverflowGroup {
        id: toolGroup
        index: 1
    }
    OverflowGroup {
        id: quantizeGroup
        index: 2
    }
    OverflowGroup {
        id: pageGroup
        index: 3
    }

    Repeater {
        id: controls
        model: strip.specs.length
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
            readonly property Item rasterRoot: Window.window && Window.window !== strip.Window.window ? Window.window.contentItem : strip
            readonly property point origin: rasterRoot === strip ? strip.windowOrigin : Qt.point(0, 0)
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
            Loader {
                id: faceLoader
                anchors.fill: parent
                active: !cell.isQuantize
                sourceComponent: ButtonFace {
                    id: face
                    surface: cell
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
                sourceComponent: QuickActionMenu {
                    id: singerPopup
                    parent: cell
                    colors: strip.colors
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
                    colors: strip.colors
                    originRoot: cell.rasterRoot
                    rootOrigin: cell.origin
                    font: strip.controlFont
                    popupType: Basic.Popup.Window
                    maximumPopupHeight: Screen.desktopAvailableHeight - 16
                    wheelEnabled: true
                    leftPadding: 12
                    rightPadding: 28
                    Accessible.name: cell.spec.title
                    onActivated: index => strip.commands.chooseQuantize(index)
                    onHoveredChanged: if (cell.isQuantize)
                        strip.commands.showHint(quant, hovered ? cell.spec.title : "", "", "")
                    background: Shape {
                        surface: cell
                        roundLeft: cell.placement.roundLeft
                        roundRight: cell.placement.roundRight
                        fill: strip.colors["toolbarFill"]
                    }
                    contentItem: ScreenLabel {
                        text: quant.displayText
                        font: strip.controlFont
                        color: strip.colors["text.primary"]
                        backgroundColor: strip.colors["toolbarFill"]
                        originRoot: Window.window ? Window.window.contentItem : null
                        rootOrigin: Geometry.originOffset(cell.rasterRoot, cell.origin)
                        alignToScenePixelCenters: true
                    }
                    indicator: ScreenPixmapIcon {
                        x: quant.width - 22
                        y: (quant.height - 16) / 2
                        width: 16
                        height: 16
                        originRoot: cell.rasterRoot
                        rootOrigin: cell.origin
                        glyph: "chevron_down_16_regular"
                        nativeSvg: true
                        tint: strip.colors["text.primary"]
                    }
                }
            }
        }
    }
}
