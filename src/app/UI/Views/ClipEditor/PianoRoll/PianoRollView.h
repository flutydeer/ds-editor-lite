#ifndef PIANOROLLVIEW_H
#define PIANOROLLVIEW_H

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "Interface/EditorInteraction.h"
#include "Interface/EditorViewState.h"

#include <lite/History/HistoryFocus.h>

#include <QWidget>

#include <memory>

class PhonemeView;
class QLabel;
class SingingClip;
class PianoRollRhiWidget;
class PianoRollContextMenuController;
class PianoKeyboardView;
class TempoLaneView;
class TimeSignatureLaneView;
class TimeAxisLaneView;
class InfoLaneHeaderView;
class DividerLine;
class QWheelEvent;
class QHideEvent;
class QShowEvent;
class QQuickItem;
class TimelineView;

class PianoRollView final : public QWidget {
    Q_OBJECT

public:
    enum class Presentation { Widget, Quick };
    explicit PianoRollView(QWidget *parent = nullptr,
                           Presentation presentation = Presentation::Widget);
    ~PianoRollView() override;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const;
    [[nodiscard]] bool hasEditorFocus() const;
    void setDataContext(SingingClip *clip) const;
    void setTrackColorIndex(int index) const;
    [[nodiscard]] PianoRollViewState viewState() const;
    bool centerAt(double tick, double keyIndex) const;
    bool setViewScale(double horizontalScale, double verticalScale) const;
    bool setTimeViewport(double centerTick, double horizontalScale) const;
    bool setPitchViewport(double centerKeyIndex, double verticalScale) const;
    bool focusEditor();
    [[nodiscard]] HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, bool animated = true) const;
    [[nodiscard]] double scaleX() const;
    [[nodiscard]] int horizontalBarValue() const;

public slots:
    void onEditModeChanged(ClipEditorGlobal::PianoRollEditMode mode) const;
    void onWheelHorScale(QWheelEvent *event) const;
    void onWheelHorScroll(QWheelEvent *event) const;
    void setHorizontalBarValue(int value) const;
    void setPlaybackPosition(double tick) const;
    void setLastPlaybackPosition(double tick) const;

signals:
    void scaleChanged(double horizontal, double vertical);
    void horizontalBarValueChanged(int value);

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void connectCanvas();
    void createStandaloneLayout();
    void updatePresentationVisibility() const;
    void layoutQuickPresentation() const;
    void refreshQuickAppearance() const;
    void refreshQuickMenuOwner();
    void executeEditCommand(EditorInteraction::Command command) const;
    void updateAutoPageTurnButtonView(bool available);
    void updateInfoLanesVisibility() const;
    void updatePianoRollVisibleRect() const;
    [[nodiscard]] double startTick() const;
    [[nodiscard]] double endTick() const;
    [[nodiscard]] double topKeyIndex() const;
    [[nodiscard]] double bottomKeyIndex() const;

    struct QuickPresentation;
    std::unique_ptr<QuickPresentation> m_quick;
    PianoRollRhiWidget *m_canvas;
    PianoRollContextMenuController *m_contextMenuController = nullptr;
    PianoKeyboardView *m_keyboardView = nullptr;
    TimelineView *m_timelineView = nullptr;
    PhonemeView *m_phonemeView = nullptr;
    TempoLaneView *m_tempoLane = nullptr;
    TimeSignatureLaneView *m_timeSignatureLane = nullptr;
    TimeAxisLaneView *m_timeLane = nullptr;
    InfoLaneHeaderView *m_tempoLaneHeader = nullptr;
    InfoLaneHeaderView *m_timeSignatureLaneHeader = nullptr;
    InfoLaneHeaderView *m_timeLaneHeader = nullptr;
    DividerLine *m_laneBottomDivider = nullptr;
    DividerLine *m_laneBottomDividerLeft = nullptr;
    QLabel *m_lbTip = nullptr;
    mutable SingingClip *m_clip = nullptr;
    mutable ClipEditorGlobal::PianoRollEditMode m_editMode = ClipEditorGlobal::Select;
};



#endif // PIANOROLLVIEW_H
