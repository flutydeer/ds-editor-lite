#ifndef NATIVEDESKTOPTESTS_H
#define NATIVEDESKTOPTESTS_H

#include "../TestSupport/ProjectSnapshot.h"

#include <QObject>
#include <QScopeGuard>
#include <QStringList>
#include <chrono>
#include <memory>

class GuiAppFixture;

namespace TestSupport {
    class ClipboardSnapshot;
}

class NativeDesktopTests final : public QObject {
    Q_OBJECT

public:
    NativeDesktopTests();
    ~NativeDesktopTests() override;
    static void initMain();

private slots:
    void initTestCase();
    void cleanupTestCase();
    void visibilityAndCollapsedPane();
    void reparentAndDestructionKeepGripOwnership();
    void customWindowButtonsKeepTheDetachedPanelAndDocument_data();
    void customWindowButtonsKeepTheDetachedPanelAndDocument();
    void mainWindowSplitterDragRestoresPanelSizes();
    void documentMenusReturnInputToTheVisibleEditor();
    void closingMainWindowWaitsForBackgroundTasks_data();
    void closingMainWindowWaitsForBackgroundTasks();
    void closingLastProjectWindowFollowsPlatformBehavior_data();
    void closingLastProjectWindowFollowsPlatformBehavior();
    void detachedPanelDiesWithItsMainWindow();
    void cancelingExitKeepsTheRemainingProject_data();
    void cancelingExitKeepsTheRemainingProject();
    void newAndOpenFollowTheProjectWindowPreference();
    void detachedPlaybackAndProjectClipboard();
    void exitRemembersTheLastEditorGeometry_data();
    void exitRemembersTheLastEditorGeometry();
    void dragGrip_data();
    void dragGrip();
    void effectiveDurationPolicy();
    void dialogTitleBarRuntimeUpdate();
    void progressAndTapTempoLevels();
    void toolTipImmediateCompletion();
    void toolTipAnchorScreenClamping();
    void rhiGhostReferencesUpdateFramesWithoutOwningEdits_data();
    void rhiGhostReferencesUpdateFramesWithoutOwningEdits();
    void rhiThemeAndDockingPreserveBothEditorsAndTheirDocument();
    void parameterSelectorUsesPointerAndKeyboardAfterWindowHandoff();
    void quickKeyboardReleasesItsNoteWhenHidden();
    void quickRoundedNotesPreservePenCoverageAndDrawOrder();
    void rhiNoteDrawingCommitsAndUndoUpdatesInteraction_data();
    void rhiNoteDrawingCommitsAndUndoUpdatesInteraction();
    void rhiNoteMoveCanBeCanceledAndThenCommitted_data();
    void rhiNoteMoveCanBeCanceledAndThenCommitted();
    void rhiCtrlDraggingANoteCopiesTheSelection();
    void rhiNoteDragKeepsScrollingUntilTheGestureEnds();
    void rhiMultiNoteSelectionAndMoveCommitAtomically();
    void rhiNoteResizeUndoRestoresTheHitRegion_data();
    void rhiNoteResizeUndoRestoresTheHitRegion();
    void rhiNoteEraseStrokeCancelsAndCommitsAtomically_data();
    void rhiNoteEraseStrokeCancelsAndCommitsAtomically();
    void rhiInlineTextEditingNavigatesCancelsAndUndoes_data();
    void rhiInlineTextEditingNavigatesCancelsAndUndoes();
    void rhiPitchStrokePreviewsCancelAndCommit_data();
    void rhiPitchStrokePreviewsCancelAndCommit();
    void rhiNoteSplittingSnapsAndUndoRestoresThePhrase_data();
    void rhiNoteSplittingSnapsAndUndoRestoresThePhrase();
    void rhiContextMenuTargetsRespectPronunciationAndSelection();
    void rhiPianoMenuPasteAndVisibilityUseTheFullEditor();
    void rhiPianoNavigationInputsReachTheActiveViewport();
    void rhiPianoFlickUsesTouchSampleTiming_data();
    void rhiPianoFlickUsesTouchSampleTiming();
    void rhiPianoViewportChangesReachTheNextFrame();
    void rhiTouchpadPinchLocksTheAxisWithoutEditing_data();
    void rhiTouchpadPinchLocksTheAxisWithoutEditing();
    void rhiTrackNavigationKeepsTheCanvasAndTrackListAligned();
    void coincidentClipsSelectTheVisibleClip();
    void trackRubberBandScrollsPastPartiallyVisibleClips();
    void rhiTrackWaveformAndTitleStayAlignedAtHighZoom();
    void quickWaveformColumnsMatchCosmeticPenPixels();
    void quickAudioCanvasDrawsStereoPeaksAndThePlaybackPosition();
    void quickArrangementMovesClipsAndTargetsFileDropsInSceneCoordinates();
    void rhiTrackClipTitleRenamesInline();
    void rhiTrackClipTitleSurvivesDocumentReplacement();
    void rhiPitchModulationUsesTheInferredBaseline();
    void rhiInferenceErrorBadgesExplainOverlapsAndFollowUndo();
    void rhiPitchAnchorInsertionAndCanceledDragUseTheRealEditor_data();
    void rhiPitchAnchorInsertionAndCanceledDragUseTheRealEditor();
    void rhiAnchorSelectionMovesTheGroupAtomically_data();
    void rhiAnchorSelectionMovesTheGroupAtomically();
    void rhiClipDragCommitsAcrossTracksAndUndoRestoresView_data();
    void rhiClipDragCommitsAcrossTracksAndUndoRestoresView();
    void rhiCtrlDragCopiesTheClipAndSelectsTheCopy();
    void rhiClipGroupDragCommitsAtomically_data();
    void rhiClipGroupDragCommitsAtomically();
    void rhiClipGroupTrimAndNudgeCommitAtomically();
    void rhiClipRangeAnchorClearsWithTheSelection();
    void rhiClipDragScrollsAtTheEdgeAndStopsOnCancel_data();
    void rhiClipDragScrollsAtTheEdgeAndStopsOnCancel();
    void rhiClipResizeCommitsOrCancels_data();
    void rhiClipResizeCommitsOrCancels();
    void rhiAudioClipTrimAndMovePreserveTimeAnchors();
    void rhiTrackMenuPasteAndSelectionUseTheFullEditor_data();
    void rhiTrackMenuPasteAndSelectionUseTheFullEditor();
    void rhiTrackFileDropImportsAtTheChosenSlot_data();
    void rhiTrackFileDropImportsAtTheChosenSlot();
    void rhiTrackClipDropOnAppendRowCreatesTrack();
    void rhiAppendRowDoubleClickCreatesTrack();
    void rhiFileDropScrollsUntilTheDragLeaves();
    void availableAudioDeviceRunsPublicPlayback();
    void audioSettingsRollbackWithoutAnInitializedBackend();
    void failedAudioDriverSelectionClearsTheReleasedDevice();
    void configuredMidiLoopbackFeedsLiveSynthesizer();

private:
    void runIsolatedDesktopCase(
        std::chrono::seconds interactionTimeout = std::chrono::seconds(20));
    [[nodiscard]] static QScopeGuard<void (*)()> beginIsolatedDesktopInteraction();
    bool eventFilter(QObject *object, QEvent *event) override;
    std::unique_ptr<GuiAppFixture> application;
    std::unique_ptr<TestSupport::ClipboardSnapshot> savedClipboard;
    QStringList recentInput;
};

#endif
