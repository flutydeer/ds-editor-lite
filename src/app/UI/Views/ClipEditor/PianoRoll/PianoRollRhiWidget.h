#ifndef PIANOROLLRHIWIDGET_H
#define PIANOROLLRHIWIDGET_H

#include "PianoRollCanvasItem.h"
#include "UI/Views/Common/EditorRhiWidget.h"

class EditorRhiScrollBarController;

class PianoRollRhiWidget final : public EditorRhiWidget,
                                 public IPianoRollPreviewHost,
                                 public IAnchorCommandHost {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_canvas,
                       int noteFontPixelSize READ noteFontPixelSize WRITE setNoteFontPixelSize)
    Q_PRIVATE_PROPERTY(m_canvas, QColor whiteKeyColor READ whiteKeyColor WRITE setWhiteKeyColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor blackKeyColor READ blackKeyColor WRITE setBlackKeyColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor octaveDividerColor READ octaveDividerColor WRITE setOctaveDividerColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor noteSelectedBorderColor READ noteSelectedBorderColor WRITE
                                     setNoteSelectedBorderColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor noteHandleFillColor READ noteHandleFillColor WRITE setNoteHandleFillColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor noteHandleBorderColor READ noteHandleBorderColor WRITE
                                     setNoteHandleBorderColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor noteHandleGripColor READ noteHandleGripColor WRITE setNoteHandleGripColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor pronunciationTextColor READ pronunciationTextColor WRITE
                                     setPronunciationTextColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor clipRangeOverlayColor READ clipRangeOverlayColor WRITE
                                     setClipRangeOverlayColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor paramOriginalCurveColor READ paramOriginalCurveColor WRITE
                                     setParamOriginalCurveColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor paramEditedCurveColor READ paramEditedCurveColor WRITE
                                     setParamEditedCurveColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor anchorColor READ anchorColor WRITE setAnchorColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor anchorSelectedColor READ anchorSelectedColor WRITE setAnchorSelectedColor)
    Q_PRIVATE_PROPERTY(m_canvas,
                       QColor anchorCurveColor READ anchorCurveColor WRITE setAnchorCurveColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor anchorPreviewColor READ anchorPreviewColor WRITE setAnchorPreviewColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor splitLineColor READ splitLineColor WRITE setSplitLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor barLineColor READ barLineColor WRITE setBarLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor beatLineColor READ beatLineColor WRITE setBeatLineColor)
    Q_PRIVATE_PROPERTY(m_canvas,
                       QColor commonLineColor READ commonLineColor WRITE setCommonLineColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor playPosIndicatorColor READ playPosIndicatorColor WRITE
                                     setPlayPosIndicatorColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor lastPlayPosIndicatorColor READ lastPlayPosIndicatorColor
                                     WRITE setLastPlayPosIndicatorColor)
    Q_PRIVATE_PROPERTY(m_canvas, QColor rubberBandBorderColor READ rubberBandBorderColor WRITE
                                     setRubberBandBorderColor)
    Q_PRIVATE_PROPERTY(
        m_canvas, QColor rubberBandFillColor READ rubberBandFillColor WRITE setRubberBandFillColor)

public:
    explicit PianoRollRhiWidget(QWidget *parent = nullptr);

    void setDataContext(SingingClip *clip);
    void setTrackColorIndex(int index);

    [[nodiscard]] double startTick() const;
    [[nodiscard]] double endTick() const;
    [[nodiscard]] double topKeyIndex() const;
    [[nodiscard]] double bottomKeyIndex() const;
    [[nodiscard]] double centerKeyIndex() const;
    [[nodiscard]] double scaleX() const;
    [[nodiscard]] double scaleY() const;
    [[nodiscard]] int horizontalBarValue() const;
    [[nodiscard]] PianoRollViewState viewState() const;
    bool centerAt(double tick, double keyIndex);
    bool setViewScale(double horizontalScale, double verticalScale);
    void setAutoPageTurn(bool enabled);
    [[nodiscard]] HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, bool animated = true);
    void setEditMode(ClipEditorGlobal::PianoRollEditMode mode);
    void showPianoRollPastePreview(const PianoRollPastePreviewData &data, int globalTick) override;
    void clearPianoRollPastePreview() override;
    void showPianoRollSplitPreview(int noteId, int globalTick) override;
    void clearPianoRollSplitPreview() override;
    void setSelectedAnchorInterpolation(PianoRollAnchorMode mode) override;
    void deleteSelectedAnchors() override;

public slots:
    void onWheelHorScale(QWheelEvent *event);
    void onWheelVerScale(QWheelEvent *event);
    void onWheelHorScroll(QWheelEvent *event);
    void onWheelVerScroll(QWheelEvent *event);
    void setHorizontalBarValue(int value);
    void setPlaybackPosition(double tick);
    void setLastPlaybackPosition(double tick);

signals:
    void timeRangeChanged(double startTick, double endTick);
    void keyRangeChanged(double topKeyIndex, double bottomKeyIndex);
    void scaleChanged(double horizontal, double vertical);
    void horizontalBarValueChanged(int value);
    void keyHovered(int keyIndex);
    void keyHoverCleared();
    void backendUnavailable();
    void contextMenuRequested(const PianoRollMenuContext &context);
    void autoPageTurnAvailabilityChanged(bool available);

protected:
    bool event(QEvent *event) override;

private:
    PianoRollCanvasItem *const m_canvas;
    EditorRhiScrollBarController *const m_scrollBars;
};

#endif // PIANOROLLRHIWIDGET_H
