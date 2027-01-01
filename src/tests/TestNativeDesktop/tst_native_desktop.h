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
    void customWindowButtonsKeepTheDetachedPanelAndDocument();
    void mainWindowSplitterDragRestoresPanelSizes();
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
    void effectiveDurationPolicy();
    void dialogTitleBarRuntimeUpdate();
    void progressAndTapTempoLevels();
    void toolTipImmediateCompletion();
    void toolTipAnchorScreenClamping();
    void ghostNotesStayReadOnlyAcrossDisplayChanges();
    void themeAndDockingPreserveBothEditorsAndTheirDocument();
    void noteDrawingCommitsAndUndoUpdatesInteraction_data();
    void noteDrawingCommitsAndUndoUpdatesInteraction();
    void noteMoveCanBeCanceledAndThenCommitted();
    void ctrlDraggingANoteCopiesTheSelection_data();
    void ctrlDraggingANoteCopiesTheSelection();
    void noteDragKeepsScrollingUntilTheGestureEnds_data();
    void noteDragKeepsScrollingUntilTheGestureEnds();
    void movingSelectedNotesCommitsAtomically();
    void noteResizeUndoRestoresTheHitRegion_data();
    void noteResizeUndoRestoresTheHitRegion();
    void noteEraseStrokeCancelsAndCommitsAtomically_data();
    void noteEraseStrokeCancelsAndCommitsAtomically();
    void inlineTextEditingNavigatesCancelsAndUndoes_data();
    void inlineTextEditingNavigatesCancelsAndUndoes();
    void pitchStrokePreviewsCancelAndCommit_data();
    void pitchStrokePreviewsCancelAndCommit();
    void incompatiblePitchStrokeDiscardsTheWholePreview();
    void noteSplittingSnapsAndUndoRestoresThePhrase_data();
    void noteSplittingSnapsAndUndoRestoresThePhrase();
    void contextMenuTargetsRespectPronunciationAndSelection();
    void pianoMenuPasteAndVisibilityUseTheFullEditor();
    void pianoNavigationInputsReachTheActiveViewport();
    void pianoViewportChangesReachTheNextFrame();
    void touchpadGesturesNavigateWithoutEditing_data();
    void touchpadGesturesNavigateWithoutEditing();
    void trackNavigationKeepsTheCanvasAndTrackListAligned();
    void trackRubberBandScrollsPastPartiallyVisibleClips();
    void trackWaveformAndTitleStayAlignedAtHighZoom();
    void trackTitleEditKeepsFocusWhenTheWindowResizes();
    void trackClipTitleSurvivesDocumentReplacement();
    void pitchModulationUsesTheInferredBaseline();
    void inferenceErrorBadgesExplainOverlapsAndFollowUndo();
    void pitchAnchorInsertionAndCanceledDragUseTheRealEditor_data();
    void pitchAnchorInsertionAndCanceledDragUseTheRealEditor();
    void anchorSelectionMovesTheGroupAtomically_data();
    void anchorSelectionMovesTheGroupAtomically();
    void clipDragCommitsAcrossTracksAndUndoRestoresView_data();
    void clipDragCommitsAcrossTracksAndUndoRestoresView();
    void clipGroupDragCommitsAtomically_data();
    void clipGroupDragCommitsAtomically();
    void clipGroupTrimAndNudgeCommitAtomically();
    void clipDragScrollsAtTheEdgeAndStopsOnCancel_data();
    void clipDragScrollsAtTheEdgeAndStopsOnCancel();
    void clipResizeCommitsOrCancels_data();
    void clipResizeCommitsOrCancels();
    void audioClipTrimAndMovePreserveTimeAnchors();
    void trackMenuPasteAndSelectionUseTheFullEditor_data();
    void trackMenuPasteAndSelectionUseTheFullEditor();
    void trackFileDropImportsAtTheChosenSlot_data();
    void trackFileDropImportsAtTheChosenSlot();
    void draggingFilesScrollsUntilThePointerLeaves();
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
