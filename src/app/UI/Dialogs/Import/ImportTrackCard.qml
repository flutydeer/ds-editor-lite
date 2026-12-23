pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: card
    required property var controller
    property bool busy: controller.busy === true
    property bool showLyrics: true

    readonly property font controlFont: ControlStyle.controlFont
    readonly property int headingHeight: 20
    readonly property int headingGap: 6
    readonly property int rowHeight: showLyrics ? 58 : 44
    readonly property int trackToolbarHeight: 36
    readonly property int minimumTrackListHeight: 3 * rowHeight + 6
    readonly property int preferredTrackListHeight: 5 * rowHeight + 6
    readonly property real minimumHeight: headingHeight + headingGap
        + trackToolbarHeight + minimumTrackListHeight
    readonly property real preferredHeight: headingHeight + headingGap
        + trackToolbarHeight + preferredTrackListHeight

    component Tag: ControlSurface {
        id: tag
        property string label
        implicitWidth: tagLabel.implicitWidth + 14
        implicitHeight: 20
        radius: 5
        fill: Theme.controlFillDefault
        stroke: Theme.controlBorderDefault
        ThemedLabel {
            id: tagLabel
            anchors.centerIn: parent
            text: tag.label
            font: UiMetrics.labelFont(ControlStyle.controlFont, 11)
            color: Theme.textSecondary
            elide: Qt.ElideNone
        }
    }

    component Spinner: Shape {
        id: spinner
        property int diameter: 18
        width: diameter
        height: diameter
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 2
            strokeColor: Theme.controlBorderDefault
            fillColor: "transparent"
            PathAngleArc {
                centerX: spinner.width / 2
                centerY: spinner.height / 2
                radiusX: spinner.width / 2 - 1
                radiusY: radiusX
                sweepAngle: 360
            }
        }
        ShapePath {
            strokeWidth: 2
            strokeColor: Theme.accentDefault
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: spinner.width / 2
                centerY: spinner.height / 2
                radiusX: spinner.width / 2 - 1
                radiusY: radiusX
                startAngle: 0
                sweepAngle: 100
            }
        }
        RotationAnimator {
            target: spinner
            from: 0
            to: 360
            duration: 900
            loops: Animation.Infinite
            running: spinner.visible
        }
    }

    ThemedLabel {
        id: trackHeading
        x: 10
        width: implicitWidth
        height: card.headingHeight
        text: qsTranslate("ImportDialog", "Tracks")
        font: UiMetrics.labelFont(card.controlFont, 15)
        color: Theme.textSecondary
        elide: Qt.ElideNone
    }
    Row {
        objectName: "projectImportSelectionSummary"
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 0
        height: card.headingHeight
        spacing: 4
        visible: !card.busy
        ThemedLabel {
            height: parent.height
            text: qsTranslate("ImportDialog", "Selected")
            font: UiMetrics.labelFont(card.controlFont, 12)
            color: Theme.textSecondary
            elide: Qt.ElideNone
        }
        ThemedLabel {
            height: parent.height
            text: card.controller.selectedTrackCount
            font: UiMetrics.labelFont(card.controlFont, 12)
            color: Theme.textPrimary
            elide: Qt.ElideNone
        }
        ThemedLabel {
            height: parent.height
            text: "/"
            font: UiMetrics.labelFont(card.controlFont, 12)
            color: Theme.textSecondary
            elide: Qt.ElideNone
        }
        ThemedLabel {
            height: parent.height
            text: trackList.count
            font: UiMetrics.labelFont(card.controlFont, 12)
            color: Theme.textSecondary
            elide: Qt.ElideNone
        }
    }

    Item {
        id: tracksPanel
        y: trackHeading.height + card.headingGap
        width: parent.width
        height: parent.height - y

        ControlSurface {
            anchors.fill: parent
            radius: UiMetrics.panelRadius
            fill: Theme.surfacePanel
        }

        Item {
            id: trackToolbar
            width: parent.width
            height: card.trackToolbarHeight

            DialogCheckBox {
                id: selectAll
                objectName: "projectImportSelectAll"
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                font: card.controlFont
                text: qsTranslate("ImportDialog", "Select All")
                tristate: true
                enabled: !card.busy
                checkState: card.controller.selectAllState
                nextCheckState: function() {
                    if (card.busy)
                        return card.controller.selectAllState
                    card.controller.toggleAllTracks()
                    return card.controller.selectAllState
                }
            }
            PixelAlignedRect {
                edge: Qt.TopEdge
                x: 0
                y: parent.height - 1
                width: parent.width
                height: 1
                color: Theme.borderSubtle
            }
        }

        ListView {
            id: trackList
            objectName: "projectImportTracks"
            y: trackToolbar.height
            width: parent.width
            height: parent.height - trackToolbar.height
            clip: true
            enabled: !card.busy
            model: card.controller
            currentIndex: card.controller.currentTrack
            keyNavigationEnabled: false
            activeFocusOnTab: true
            property bool keyboardCursor: false
            boundsBehavior: Flickable.StopAtBounds
            topMargin: 3
            bottomMargin: 3
            Accessible.role: Accessible.List
            Accessible.name: qsTranslate("ImportDialog", "Tracks")

            function select(row: int) {
                if (row < 0 || row >= count)
                    return
                card.controller.currentTrack = row
                positionViewAtIndex(row, ListView.Contain)
            }
            onActiveFocusChanged: keyboardCursor = activeFocus

            RowNavigation {
                id: navigation
                view: trackList
                rowHeight: card.rowHeight
                startAtFirst: true
                search: RowSearch { model: trackList.model }
                onNavigate: row => trackList.select(row)
            }
            Keys.onSpacePressed: {
                trackList.keyboardCursor = true
                if (!card.busy && trackList.currentIndex >= 0)
                    card.controller.toggleTrack(trackList.currentIndex)
            }
            Keys.onPressed: event => {
                trackList.keyboardCursor = true
                navigation.handle(event)
            }

            delegate: Item {
                id: row
                required property int index
                required property string trackName
                required property string trackDetail
                required property string trackNoteCount
                required property int trackNoteCountValue
                required property string trackLyrics
                required property bool trackAvailable
                required property bool trackChecked
                readonly property bool hasLyrics: trackLyrics.length > 0
                readonly property string noteCountText:
                    qsTranslate("ImportDialog", "%n note(s)", "", trackNoteCountValue)
                readonly property bool inlineLyrics: card.showLyrics
                readonly property int lineY: inlineLyrics ? 8 : Math.round((card.rowHeight - 20) / 2)
                readonly property bool keyboardCurrent: trackList.keyboardCursor
                    && trackList.activeFocus && row.index === trackList.currentIndex

                objectName: "projectImportTrack-" + index
                width: trackList.width
                height: card.rowHeight
                Accessible.role: Accessible.CheckBox
                Accessible.name: trackName
                Accessible.description: (trackDetail.length ? trackDetail + ", " : "")
                    + noteCountText
                    + (inlineLyrics ? ", "
                        + (hasLyrics ? trackLyrics : qsTranslate("ImportDialog", "No lyrics")) : "")
                Accessible.checkable: trackAvailable
                Accessible.checked: trackChecked
                Accessible.onPressAction: {
                    trackList.select(index)
                    if (trackAvailable && !card.busy)
                        card.controller.toggleTrack(index)
                }

                Rectangle {
                    x: 6
                    width: parent.width - 12
                    height: parent.height
                    radius: 6
                    color: row.keyboardCurrent ? Theme.selectionInactiveFill
                        : hover.hovered && !card.busy ? Theme.editorTrackHover : "transparent"
                }

                CheckIndicator {
                    id: indicator
                    x: 12
                    y: Math.round((row.height - height) / 2)
                    enabled: row.trackAvailable && !card.busy
                    hovered: hover.hovered
                    checkState: row.trackChecked ? Qt.Checked : Qt.Unchecked
                }

                Item {
                    id: rowContent
                    x: 36
                    y: 0
                    width: Math.max(0, parent.width - 46)
                    height: parent.height

                    Item {
                        id: mainRow
                        x: 0
                        y: row.lineY
                        width: parent.width
                        height: 20

                        ThemedLabel {
                            id: nameLabel
                            x: 0
                            y: 0
                            width: Math.min(implicitWidth,
                                            Math.max(0, mainRow.width - tags.width - 8))
                            height: parent.height
                            text: row.trackName
                            font: card.controlFont
                            color: row.trackAvailable
                                ? (row.trackChecked ? Theme.textEmphasis : Theme.textPrimary)
                                : Theme.controlForegroundDisabled
                            elide: Qt.ElideRight
                        }
                        Row {
                            id: tags
                            x: nameLabel.width + 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            opacity: row.trackAvailable ? 1 : 0.55
                            Tag {
                                visible: row.trackDetail.length > 0
                                label: row.trackDetail
                            }
                            Tag {
                                label: row.noteCountText
                            }
                        }
                    }

                    ThemedLabel {
                        id: lyricsLabel
                        objectName: "projectImportTrackLyrics-" + row.index
                        visible: row.inlineLyrics
                        x: 0
                        y: 30
                        width: parent.width
                        height: 19
                        text: row.hasLyrics
                            ? row.trackLyrics
                            : qsTranslate("ImportDialog", "No lyrics")
                        font: UiMetrics.labelFont(card.controlFont, 12)
                        color: row.trackAvailable
                            ? Theme.textSecondary
                            : Theme.controlForegroundDisabled
                        opacity: row.hasLyrics ? 1 : 0.62
                        elide: Qt.ElideRight
                    }
                }

                PixelAlignedRect {
                    edge: Qt.TopEdge
                    x: 32
                    y: parent.height - 1
                    width: parent.width - 40
                    height: 1
                    color: Theme.borderSubtle
                    visible: row.index < trackList.count - 1
                }

                HoverHandler {
                    id: hover
                    enabled: !card.busy
                }
                RowTapHandler {
                    view: trackList
                    onActivated: (modifiers, position) => {
                        trackList.keyboardCursor = false
                        trackList.select(row.index)
                        if (!card.busy && row.trackAvailable)
                            card.controller.toggleTrack(row.index)
                    }
                }
            }

            ViewportOverlayBar { viewport: trackList }
        }

        Rectangle {
            anchors.fill: parent
            z: 20
            visible: card.busy
            radius: UiMetrics.panelRadius
            color: Theme.surfaceWindow
            opacity: 0.86
        }
        Column {
            objectName: "projectImportLoading"
            anchors.centerIn: parent
            z: 21
            visible: card.busy
            spacing: 9
            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                diameter: 19
            }
            ThemedLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTranslate("ImportDialog", "Re-parsing MIDI channels...")
                font: UiMetrics.labelFont(card.controlFont, 13)
                color: Theme.textPrimary
                elide: Qt.ElideNone
            }
        }
    }

    Connections {
        target: card.controller
        function onModelReset() {
            trackList.positionViewAtBeginning()
        }
    }
}
