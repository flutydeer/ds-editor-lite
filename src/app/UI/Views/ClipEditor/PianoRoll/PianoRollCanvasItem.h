#ifndef PIANOROLLCANVASITEM_H
#define PIANOROLLCANVASITEM_H

#include "Interface/EditorViewState.h"
#include "PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/EditorModifierWatcher.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include "UI/Views/Common/EditorCanvasItem.h"
#include <lite/Core/SingletonRegistry.h>
#include "UI/Views/Common/EditorTouchTarget.h"

#include <lite/History/HistoryFocus.h>
#include <QAccessible>

#include <memory>

class QEvent;
class QContextMenuEvent;
class QHoverEvent;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;
class SingingClip;

class PianoRollCanvasItem final : public EditorCanvasItem,
                                  public IPianoRollPreviewHost,
                                  public IAnchorCommandHost,
                                  public EditorTouchTarget,
                                  public EditorPenTarget,
                                  private QAccessible::ActivationObserver {
    Q_OBJECT
    Q_PROPERTY(QString accessibleLabel READ accessibleLabel NOTIFY accessibleContentChanged)
    Q_PROPERTY(QString accessibleDescription READ accessibleDescription NOTIFY accessibleContentChanged)
    Q_PROPERTY(int noteFontPixelSize READ noteFontPixelSize WRITE setNoteFontPixelSize)
    Q_PROPERTY(QColor whiteKeyColor READ whiteKeyColor WRITE setWhiteKeyColor)
    Q_PROPERTY(QColor blackKeyColor READ blackKeyColor WRITE setBlackKeyColor)
    Q_PROPERTY(QColor octaveDividerColor READ octaveDividerColor WRITE setOctaveDividerColor)
    Q_PROPERTY(QColor noteSelectedBorderColor READ noteSelectedBorderColor WRITE
                   setNoteSelectedBorderColor)
    Q_PROPERTY(QColor noteHandleFillColor READ noteHandleFillColor WRITE setNoteHandleFillColor)
    Q_PROPERTY(
        QColor noteHandleBorderColor READ noteHandleBorderColor WRITE setNoteHandleBorderColor)
    Q_PROPERTY(QColor noteHandleGripColor READ noteHandleGripColor WRITE setNoteHandleGripColor)
    Q_PROPERTY(
        QColor pronunciationTextColor READ pronunciationTextColor WRITE setPronunciationTextColor)
    Q_PROPERTY(
        QColor clipRangeOverlayColor READ clipRangeOverlayColor WRITE setClipRangeOverlayColor)
    Q_PROPERTY(QColor paramOriginalCurveColor READ paramOriginalCurveColor WRITE
                   setParamOriginalCurveColor)
    Q_PROPERTY(
        QColor paramEditedCurveColor READ paramEditedCurveColor WRITE setParamEditedCurveColor)
    Q_PROPERTY(QColor anchorColor READ anchorColor WRITE setAnchorColor)
    Q_PROPERTY(QColor anchorSelectedColor READ anchorSelectedColor WRITE setAnchorSelectedColor)
    Q_PROPERTY(QColor anchorCurveColor READ anchorCurveColor WRITE setAnchorCurveColor)
    Q_PROPERTY(QColor anchorPreviewColor READ anchorPreviewColor WRITE setAnchorPreviewColor)
    Q_PROPERTY(QColor splitLineColor READ splitLineColor WRITE setSplitLineColor)
    Q_PROPERTY(QColor barLineColor READ barLineColor WRITE setBarLineColor)
    Q_PROPERTY(QColor beatLineColor READ beatLineColor WRITE setBeatLineColor)
    Q_PROPERTY(QColor commonLineColor READ commonLineColor WRITE setCommonLineColor)
    Q_PROPERTY(
        QColor playPosIndicatorColor READ playPosIndicatorColor WRITE setPlayPosIndicatorColor)
    Q_PROPERTY(QColor lastPlayPosIndicatorColor READ lastPlayPosIndicatorColor WRITE
                   setLastPlayPosIndicatorColor)
    Q_PROPERTY(
        QColor rubberBandBorderColor READ rubberBandBorderColor WRITE setRubberBandBorderColor)
    Q_PROPERTY(QColor rubberBandFillColor READ rubberBandFillColor WRITE setRubberBandFillColor)

public:
    enum class ThemeSource { ApplicationPalette, HostProperties };
    explicit PianoRollCanvasItem(QQuickItem *parent = nullptr,
                                 ThemeSource theme = ThemeSource::ApplicationPalette);
    ~PianoRollCanvasItem() override;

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

    void setPresentationEnabled(bool enabled);
    void interruptNavigation();
    bool routePointerInput(QEvent *event);
    bool inlineEditorContains(const QPointF &position) const;
    void clearPointerHover();
    void setScrollOffset(const QPointF &offset);
    [[nodiscard]] QSizeF scrollContentSize() const;
    [[nodiscard]] QPointF scrollOffset() const;
    [[nodiscard]] QSizeF scrollSteps() const;
    [[nodiscard]] QString accessibleLabel() const;
    [[nodiscard]] QString accessibleDescription() const;

public slots:
    void onWheelHorScale(QWheelEvent *event);
    void onWheelVerScale(QWheelEvent *event);
    void onWheelHorScroll(QWheelEvent *event);
    void onWheelVerScroll(QWheelEvent *event);
    void setHorizontalBarValue(int value);
    void setPlaybackPosition(double tick);
    void setLastPlaybackPosition(double tick);

signals:
    void accessibleContentChanged();
    void timeRangeChanged(double startTick, double endTick);
    void keyRangeChanged(double topKeyIndex, double bottomKeyIndex);
    void scaleChanged(double horizontal, double vertical);
    void horizontalBarValueChanged(int value);
    void keyHovered(int keyIndex);
    void keyHoverCleared();
    void scrollMetricsChanged();
    void contextMenuRequested(const PianoRollMenuContext &context);
    void autoPageTurnAvailabilityChanged(bool available);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void updatePolish() override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;

    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    bool showContextMenu(QContextMenuEvent *event);
    void rebuildSnapshot(EditorRhiFrameData &frame) override;
    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const override;

    // --- EditorTouchTarget ---
    void stopTouchViewportAnimation() override;
    void panTouchViewportBy(const QPointF &deltaPixels) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;
    [[nodiscard]] ContentHit touchContentAt(const QPointF &viewportPosition) const override;
    [[nodiscard]] BlankDragAction touchBlankDragAction() const override;
    [[nodiscard]] bool touchFingerEdits() const override;
    void cancelTouchPointerInteraction() override;
    [[nodiscard]] bool touchRelayTextBegin(const QPointF &viewportPosition) override;
    void touchRelayTextMove(const QPointF &viewportPosition) override;
    void touchRelayTextEnd(const QPointF &viewportPosition) override;
    void touchRelayTextCancel() override;

    // --- EditorPenTarget ---
    // Mirrors the legacy piano roll's strategy table: the note tools erase
    // notes, the pitch tools erase a parameter curve, everything else has the
    // stroke swallowed. No arming hook is needed here, because this backend
    // routes the erase intent itself when it starts an interaction.
    [[nodiscard]] EditorPenEraser penEraserAction() const override;

private:
    class Private;
    const SingletonRegistry::Context m_context;
    const bool m_applicationAppearance;
    std::unique_ptr<Private> d;
    QPointer<QObject> m_accessibility;
    void accessibilityActiveChanged(bool active) override;
    QPointer<QQuickWindow> m_watchedWindow;
    QMetaObject::Connection m_visibility, m_activation;
    bool m_presentationEnabled = true;
    // Reports the modifier presses and releases that arrive while a note
    // gesture owns the pointer but not the keyboard focus.
    EditorModifierWatcher *m_modifierWatcher = nullptr;

    void notifyViewportChanged();
    void watchWindow(QQuickWindow *window);
    bool presented() const;
    void applyTheme();

public:
    int noteFontPixelSize() const;
    void setNoteFontPixelSize(int size);
    QColor whiteKeyColor() const;
    void setWhiteKeyColor(const QColor &color);
    QColor blackKeyColor() const;
    void setBlackKeyColor(const QColor &color);
    QColor octaveDividerColor() const;
    void setOctaveDividerColor(const QColor &color);
    QColor noteSelectedBorderColor() const;
    void setNoteSelectedBorderColor(const QColor &color);
    QColor noteHandleFillColor() const;
    void setNoteHandleFillColor(const QColor &color);
    QColor noteHandleBorderColor() const;
    void setNoteHandleBorderColor(const QColor &color);
    QColor noteHandleGripColor() const;
    void setNoteHandleGripColor(const QColor &color);
    QColor pronunciationTextColor() const;
    void setPronunciationTextColor(const QColor &color);
    QColor clipRangeOverlayColor() const;
    void setClipRangeOverlayColor(const QColor &color);
    QColor paramOriginalCurveColor() const;
    void setParamOriginalCurveColor(const QColor &color);
    QColor paramEditedCurveColor() const;
    void setParamEditedCurveColor(const QColor &color);
    QColor anchorColor() const;
    void setAnchorColor(const QColor &color);
    QColor anchorSelectedColor() const;
    void setAnchorSelectedColor(const QColor &color);
    QColor anchorCurveColor() const;
    void setAnchorCurveColor(const QColor &color);
    QColor anchorPreviewColor() const;
    void setAnchorPreviewColor(const QColor &color);
    QColor splitLineColor() const;
    void setSplitLineColor(const QColor &color);
    QColor barLineColor() const;
    void setBarLineColor(const QColor &color);
    QColor beatLineColor() const;
    void setBeatLineColor(const QColor &color);
    QColor commonLineColor() const;
    void setCommonLineColor(const QColor &color);
    QColor playPosIndicatorColor() const;
    void setPlayPosIndicatorColor(const QColor &color);
    QColor lastPlayPosIndicatorColor() const;
    void setLastPlayPosIndicatorColor(const QColor &color);
    QColor rubberBandBorderColor() const;
    void setRubberBandBorderColor(const QColor &color);
    QColor rubberBandFillColor() const;
    void setRubberBandFillColor(const QColor &color);
};

#endif // PIANOROLLCANVASITEM_H
