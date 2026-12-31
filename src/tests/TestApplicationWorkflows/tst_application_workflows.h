#pragma once

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"
#include "../TestSupport/ProjectSnapshot.h"

#include <QObject>
#include <QTemporaryDir>

#include <memory>

class SingingClip;
class InferPiece;
class InferPipeline;
class Note;

class ApplicationWorkflowTests final : public QObject {
    Q_OBJECT

private slots:
    void audioExportRespectsRangeMixAndMute();
    void separatedAudioExportRejectsCollisionsAndKeepsTrackSignals();
    void encodedAudioExportsProduceReadableFiles_data();
    void encodedAudioExportsProduceReadableFiles();
    void cancelingAudioExportPreservesExistingFilesAndMixer();
    void audioExportNeverOverwritesWithoutConfirmation();
    void exportWaitsForResolvedAudio_data();
    void exportWaitsForResolvedAudio();
    void exportRejectsUnrenderableVoice_data();
    void exportRejectsUnrenderableVoice();
    void exportRecoversCanceledInferenceAndIgnoresUnselectedFailures();
    void exportWaitsForInitialWordConversion();
    void trimmedVoiceUsesClipRelativeSamples_data();
    void trimmedVoiceUsesClipRelativeSamples();
    void trimmedVoiceRequiresOnlyAudiblePieces_data();
    void trimmedVoiceRequiresOnlyAudiblePieces();
    void offlineExportDoesNotShareThePlaybackGraph();
    void playbackLoopOwnsTheProjectEnd_data();
    void playbackLoopOwnsTheProjectEnd();
    void controlledPlaybackLoopsAndBuffers();
    void audioClipRangeChangesWaitForActiveReads_data();
    void audioClipRangeChangesWaitForActiveReads();
    void audioClipTrimmingAndMovingPreserveRealtimeDurations();
    void clipboardPayloadWithoutSourceRouteKeepsTheCascadeOff();
    void customExportPresetPersistsAndProducesIntegerWave();
    void audioExportTemplatePreservesDotsInProjectName();
    void audioExportRejectsMp3BitrateTheSampleRateCannotEncode();
    void jsonWriteFailurePreservesPreviousFile_data();
    void jsonWriteFailurePreservesPreviousFile();
    void unreadablePreferencesRemainProtectedUntilRestart_data();
    void unreadablePreferencesRemainProtectedUntilRestart();
    void legacyPreferencesKeepGeneratedPortAcrossRestarts();
    void legacyThemeSurvivesUnrelatedPreferenceSave();
    void preferencesPreserveExtensionsAndPublishOnlyCommittedChanges();
    void speakerMixPresetEditsPreserveExtensionFields();
    void documentsShareEffectiveSettingsAndPackageRootsUntilRestart();

    void initTestCase();

    void init();
    void publicEditsValidateOnlyRelevantInferenceChanges();
    void pitchPredictionAllowsManualPronunciation();
    void savingAcrossPredictionsRequiresTheObservedDestination();

    void changedTargetInputDropsResult_data();

    void speakerMixPresetPersistsThroughTheProductionStore();
    void publicSpeakerMixPresetsResolveAndPreserveAppliedVoices();

    void lyricRulesUseTheProductionRuntimeAndPersistence_data();
    void lyricRulesUseTheProductionRuntimeAndPersistence();

    void projectBatchImportUsesRealLoaders_data();

    void projectBatchImportUsesRealLoaders();
    void packageRefreshRecoversAfterFailedInitialization();
    void packageRefreshReportsThrowingCommitGate();
    void packageRefreshPreservesCatalogAndReportsInvalidRoots();
    void packageVersionsResolveConsistentlyAcrossCatalogAndDspx();
    void packageRefreshPreservesEditedPronunciationAndTiming();
    void failedPhonemeConversionKeepsTimingWithoutReusingGeneratedNames();
    void localizedPackageMetadataLoadsAndUpdatesWithTheVersion_data();
    void localizedPackageMetadataLoadsAndUpdatesWithTheVersion();
    void publicProjectLoadChecksPlansAndParserFailures();
    void publicSaveChecksTheCurrentPathBeforeReplacingTheDocument_data();
    void publicSaveChecksTheCurrentPathBeforeReplacingTheDocument();
    void publicProjectLoadChecksPlansAndParserFailures_data();
    void libreSvipProcessFailuresLeaveTheDocumentUntouched_data();
    void libreSvipProcessFailuresLeaveTheDocumentUntouched();

    void extractionPreparationRejectsMissingResourcesAndChangedSources_data();
    void extractionPreparationRejectsMissingResourcesAndChangedSources();
    void audioBatchFailurePolicy_data();

    void audioBatchFailurePolicy();

    void audioBatchCancellationReleasesRetry();
    void audioBatchCancellationReleasesRetry_data();
    void closingSecondaryDocumentDrainsAudioImport_data();
    void closingSecondaryDocumentDrainsAudioImport();
    void failedHeadlessOpensRetireOnlyUntouchedDocuments();
    void publicOpensKeepResultsAfterTemporaryDocumentsClose_data();
    void publicOpensKeepResultsAfterTemporaryDocumentsClose();
    void audioWorkerFailureIsTerminal_data();
    void audioWorkerFailureIsTerminal();
    void audioBatchValidationDoesNotStartTasks_data();
    void audioBatchValidationDoesNotStartTasks();
    void audioBatchRejectsChangesBeforeCommit_data();
    void audioBatchRejectsChangesBeforeCommit();
    void acousticCacheWriteFailureCanBeRetried();
    void cacheCleanupProtectsRestoredInference();
    void inferenceFailureAndCancellationAllowRetry_data();
    void inferenceFailureAndCancellationAllowRetry();
    void languageTasksKeepMixedResultsAligned();
    void builtInG2pKeepsConcurrentLyricsAligned_data();
    void builtInG2pKeepsConcurrentLyricsAligned();
    void g2pOnnxSessionTranslatesInputsAndRecoversAfterFailure();
    void publicAudioPathUpdatesPrepareCommitAndUndo_data();
    void publicAudioPathUpdatesPrepareCommitAndUndo();

    void clipInferenceResultsRespectEditSession_data();

    void clipInferenceResultsRespectEditSession();
    void modelInferenceWaitsForEditingBeforeApplying_data();
    void modelInferenceWaitsForEditingBeforeApplying();
    void editingParametersRestartsOnlyDependentInference_data();
    void editingParametersRestartsOnlyDependentInference();
    void queuedCacheProbeCannotRestoreAudioAfterAnEdit();
    void changingSamplingSettingsRestartsRunningInference_data();
    void changingSamplingSettingsRestartsRunningInference();
    void changingSpeakerMixRefreshesExistingInference();
    void playbackWindowPrioritizesAndSuspendsAcousticInference();
    void playbackRecoversAfterPublicInferenceCancellation_data();
    void playbackRecoversAfterPublicInferenceCancellation();
    void voiceExportPreparationInterruptionsAllowRetry_data();
    void voiceExportPreparationInterruptionsAllowRetry();
    void movingInheritedVoiceReusesOrRebuildsInference_data();
    void movingInheritedVoiceReusesOrRebuildsInference();
    void toneShiftSurvivesResegmentationAndReopen();
    void movingSingingClipsRespectsRelativeTempo_data();
    void movingSingingClipsRespectsRelativeTempo();
    void initialWordConversionSurvivesRenderEdits_data();
    void initialWordConversionSurvivesRenderEdits();
    void editingOnePronunciationKeepsInitialConversionForOtherNotes_data();
    void editingOnePronunciationKeepsInitialConversionForOtherNotes();

    void unavailableInferenceProviderFallsBackAndExits();
    void availableGpuSelectionInitializesAndExits();

    void changedTargetInputDropsResult();

    void removedTargetDropsResult_data();

    void removedTargetDropsResult();

    void unchangedInputSurvivesRevisionDrift_data();

    void unchangedInputSurvivesRevisionDrift();

    void editSessionControlsResultDeferral_data();

    void editSessionControlsResultDeferral();

    void restartInferenceReleasesReplacedTask();
    void restartInferenceReleasesReplacedTask_data();

    void publicInferenceStartsBeforeQueuedDocumentChanges_data();
    void publicInferenceStartsBeforeQueuedDocumentChanges();
    void publicParameterTransformsUseCapabilitiesAndPreserveOtherRanges_data();
    void publicParameterTransformsUseCapabilitiesAndPreserveOtherRanges();
    void publicInferenceStatusAssociatesTasksWithTheirScope();
    void publicInferenceOwnsItsStageAndRejectsOverlappingRequests();
    void publicInferenceResetsPreserveEachPiecesMissingPrerequisites();
    void replacingAPublicInferenceRunCannotTransferOwnership_data();
    void replacingAPublicInferenceRunCannotTransferOwnership();
    void cancelingSharedInferenceIsIsolatedAcrossDocuments_data();
    void cancelingSharedInferenceIsIsolatedAcrossDocuments();
    void reservedInferenceRejectsAReplacedSingerSession();
    void acousticInferenceRetriesOneUnrelatedCatalogChange_data();
    void acousticInferenceRetriesOneUnrelatedCatalogChange();

    void offlineExportRestoresMixerState_data();

    void offlineExportRestoresMixerState();

    void cleanup();

    void cleanupTestCase();

private:
    void prepareInferenceTarget(AppStatus::ModuleStatus &previousPackageStatus);
    void prepareVoicebankTarget();
    static bool inferenceSettled(const SingingClip *clip);

    void verifyAcousticGate(InferPipeline &pipeline, bool immediateExpected, bool completeFirst);

    Automation::CoreRuntime &runtime();

    Automation::CommandContext commandContext();

    QTemporaryDir dataRoot;
    QByteArray previousDataRoot;
    bool dataRootInstalled = false;
    std::unique_ptr<AppContext> context;
    Automation::TrackId trackId;
    SingingClip *clip = nullptr;
    SingingClip *otherClip = nullptr;
    InferPiece *piece = nullptr;
    Note *note = nullptr;
};
