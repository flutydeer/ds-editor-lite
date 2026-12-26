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
class PianoRollController;
class PianoRollRenderer;

class PianoRollCanvasItem final : public EditorCanvasItem,
                                  public IPianoRollPreviewHost,
                                  public IAnchorCommandHost,
                                  public EditorTouchTarget,
                                  public EditorPenTarget,
                                  private QAccessible::ActivationObserver {
    Q_OBJECT
    Q_PROPERTY(QString accessibleLabel READ accessibleLabel NOTIFY accessibleContentChanged)
    Q_PROPERTY(QString accessibleDescription READ accessibleDescription NOTIFY accessibleContentChanged)

public:
    explicit PianoRollCanvasItem(QQuickItem *parent = nullptr);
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
    bool panTimeBy(double delta, Qt::ScrollPhase phase);
    [[nodiscard]] bool isHorizontalTouchNavigationActive() const;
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
    void rebuildSnapshot(EditorCanvasFrame &frame) override;
    void appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const override;

    // --- EditorTouchTarget ---
    void stopTouchViewportAnimation() override;
    Qt::Orientations panTouchViewportBy(QPointF deltaPixels, Qt::ScrollPhase phase) override;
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
    // The active tool determines whether the eraser affects notes or pitch.
    [[nodiscard]] EditorPenEraser penEraserAction() const override;

private:
    friend class PianoRollController;
    friend class PianoRollRenderer;
    const SingletonRegistry::Context m_context;
    std::unique_ptr<PianoRollController> d;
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
};

#endif // PIANOROLLCANVASITEM_H
