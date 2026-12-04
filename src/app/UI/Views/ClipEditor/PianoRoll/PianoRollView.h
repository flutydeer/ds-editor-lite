#ifndef PIANOROLLVIEW_H
#define PIANOROLLVIEW_H

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "Interface/EditorInteraction.h"
#include "Interface/EditorViewState.h"

#include <lite/History/HistoryFocus.h>

#include <QObject>

#include <memory>

class PhonemeItem;
class SingingClip;
class PianoRollCanvasItem;
class PianoRollContextMenuController;
class PianoRollKeyboardItem;
class InfoLaneItem;
class QWheelEvent;
class QQuickItem;
class TimelineItem;

class PianoRollView final : public QObject {
    Q_OBJECT

public:
    explicit PianoRollView(QObject *parent = nullptr);
    ~PianoRollView() override;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const;
    static constexpr int minimumHeight() { return 128; }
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
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void connectCanvas();
    void updatePresentationVisibility() const;
    void layoutQuickPresentation() const;
    void refreshQuickAppearance() const;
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
    PianoRollCanvasItem *m_canvas;
    PianoRollContextMenuController *m_contextMenuController = nullptr;
    PianoRollKeyboardItem *m_keyboardView = nullptr;
    TimelineItem *m_timelineView = nullptr;
    PhonemeItem *m_phonemeView = nullptr;
    InfoLaneItem *m_tempoLane = nullptr;
    InfoLaneItem *m_timeSignatureLane = nullptr;
    InfoLaneItem *m_timeLane = nullptr;
    InfoLaneItem *m_tempoLaneHeader = nullptr;
    InfoLaneItem *m_timeSignatureLaneHeader = nullptr;
    InfoLaneItem *m_timeLaneHeader = nullptr;
    mutable SingingClip *m_clip = nullptr;
    mutable int m_trackColorIndex = 0;
    mutable ClipEditorGlobal::PianoRollEditMode m_editMode = ClipEditorGlobal::Select;
};



#endif // PIANOROLLVIEW_H
