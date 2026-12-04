#ifndef TRACKSVIEW_H
#define TRACKSVIEW_H

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include "Interface/EditorInteraction.h"
#include "Interface/EditorViewState.h"
#include <lite/History/HistoryFocus.h>
#include "TrackDropSlot.h"
#include "UI/Views/Common/PanelView.h"
#include <QPointer>

#include <array>


class TrackControlView;
class TrackListView;
class TracksRhiWidget;
class TimelineView;
class TempoLaneView;
class TimeSignatureLaneView;
class TimeAxisLaneView;
class InfoLaneHeaderView;
class TrackListHeaderView;
class TrackEditorContextMenuController;
class TrackEditorPresentation;
class QQuickItem;
class QQuickWidget;
class QSplitter;
class ChannelView;

class TrackEditorView final : public PanelView {
    Q_OBJECT

public:
    explicit TrackEditorView(QWidget *parent = nullptr);
    ~TrackEditorView() override;

    [[nodiscard]] QQuickItem *quickContent() const;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] bool panelVisible() const override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

    [[nodiscard]] TrackPanelViewState viewState() const;
    bool centerAt(double tick, double trackIndex) const;
    bool setViewScale(double horizontalScale, double verticalScale) const;
    bool setViewport(const TrackPanelViewState &state) const;
    bool focusEditor();
    [[nodiscard]] HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, bool animated) const;
    // Visible grid spacing around the requested tick.
    [[nodiscard]] int currentGridStep(int atTick) const;

public slots:
    void onModelChanged();
    void onTrackChanged(AppModel::TrackChangeType type, qsizetype index, Track *track);
    void onTrackMoved(qsizetype from, qsizetype to);
    void onPositionChanged(double tick) const;
    void onLastPositionChanged(double tick) const;

signals:
    void trackCountChanged(qsizetype count);
    void setPositionTriggered(double tick);

private slots:
    void onViewScaleChanged(qreal sx, qreal sy) const;
    static void onRemoveTrackTriggered(int id);

private:
    struct HeaderRow {
        QQuickWidget *sidebar;
        QQuickWidget *timeline;
        int height;
        bool visible;
    };

    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void showStandalonePresentation();
    void updateLaneVisibility();
    void layoutQuickPresentation();
    [[nodiscard]] std::array<HeaderRow, 4> headerRows() const;
    QList<QQuickWidget *> quickViews() const;
    void connectCanvas();
    void executeEditCommand(EditorInteraction::Command command) const;
    void handleExternalDrop(const TrackDropSlot &slot, const QList<QUrl> &urls);

    TrackListView *m_trackListView = nullptr;
    TrackListHeaderView *m_trackListHeader;
    TracksRhiWidget *m_canvas;
    TimelineView *m_timeline;
    TempoLaneView *m_tempoLane;
    InfoLaneHeaderView *m_tempoLaneHeader;
    TimeSignatureLaneView *m_timeSignatureLane;
    InfoLaneHeaderView *m_timeSignatureLaneHeader;
    TimeAxisLaneView *m_timeLane;
    InfoLaneHeaderView *m_timeLaneHeader;
    TrackEditorContextMenuController *m_contextMenuController = nullptr;
    QSplitter *m_splitter = nullptr;
    TrackEditorPresentation *m_quickContent;
    QPointer<QQuickItem> m_quickSlot;
    QList<QMetaObject::Connection> m_quickSlotConnections;
    qreal m_quickSidebarWidth = 0;
    bool m_quickAttached = false;
    bool m_syncingVerticalScroll = false;

    void onTrackInserted(Track *dsTrack, qsizetype trackIndex);
    void onClipChanged(Track::ClipChangeType type);
    void onTrackRemoved(const Track *dsTrack, qsizetype index);
    void setSelectedTrackIndex(int trackIndex) const;
    void syncSelectedTrackToList(int trackIndex) const;
    void updateAutoPageTurnButtonView(bool available);
};



#endif // TRACKSVIEW_H
