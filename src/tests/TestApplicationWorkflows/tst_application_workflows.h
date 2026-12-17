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
    void controlledPlaybackLoopsAndBuffers();
    void audioClipRangeChangesWaitForActiveReads_data();
    void audioClipRangeChangesWaitForActiveReads();
    void audioClipTrimmingAndMovingPreserveRealtimeDurations();
    void clipboardPayloadWithoutSourceRouteKeepsTheCascadeOff();
    void customExportPresetPersistsAndProducesIntegerWave();
    void audioExportRejectsMp3BitrateTheSampleRateCannotEncode();

    void initTestCase();

    void init();

    void changedTargetInputDropsResult_data();

    void speakerMixPresetPersistsThroughTheProductionStore();
    void presetTimestampsWithoutOffsetsUseUtc();
    void publicSpeakerMixPresetsResolveAndPreserveAppliedVoices();

    void lyricRulesUseTheProductionRuntimeAndPersistence_data();
    void lyricRulesUseTheProductionRuntimeAndPersistence();
    void cmnTaggerPinyinRuleMatchesTheRoutedSyllableTable();
    void settingsLanguageCandidatesIncludeBuiltinDefaults();

    void projectBatchImportUsesRealLoaders_data();

    void projectBatchImportUsesRealLoaders();
    void packageRefreshPreservesCatalogAndReportsInvalidRoots();
    void packageReloadReadsUpdatesWhilePipelineIsLeased();
    void singerCapabilitySummaryProjectsVocoderPitchControlAndPhonemes();
    void fillLyricPreservesSingerReservedMarkers();
    void fillLyricReportsWordConversionFailures();
    void disjointModelPhonemesDisableLanguageCoverage();
    void packageLanguageReadinessUsesTheCatalogSnapshot();
    void defaultLyricComesFromTheVoicebank();
    void singerSpeakerCatalogPreservesOrderAndAvailability_data();
    void singerSpeakerCatalogPreservesOrderAndAvailability();
    void localizedPackageMetadataLoadsAndUpdatesWithTheVersion_data();
    void localizedPackageMetadataLoadsAndUpdatesWithTheVersion();
    void publicProjectLoadChecksPlansAndParserFailures();
    void publicSaveChecksTheCurrentPathBeforeReplacingTheDocument_data();
    void publicSaveChecksTheCurrentPathBeforeReplacingTheDocument();
    void publicProjectLoadChecksPlansAndParserFailures_data();
    void libreSvipProcessFailuresLeaveTheDocumentUntouched_data();
    void libreSvipProcessFailuresLeaveTheDocumentUntouched();

    void extractionPreparationRejectsMissingResourcesAndChangedSources_data();
    void pitchExtractionRejectsMisalignedVoicing();
    void extractionRejectsEmptyAnalyzerResult();
    void pitchExtractionRejectsNonFiniteFrequencies();
    void pitchExtractionValidatesTiming_data();
    void pitchExtractionValidatesTiming();
    void extractionPreparationRejectsMissingResourcesAndChangedSources();
    void audioBatchFailurePolicy_data();

    void audioBatchFailurePolicy();

    void audioBatchCancellationReleasesRetry();
    void audioBatchCancellationReleasesRetry_data();
    void audioBatchValidationDoesNotStartTasks_data();
    void audioBatchValidationDoesNotStartTasks();
    void audioBatchRejectsChangesBeforeCommit_data();
    void audioBatchRejectsChangesBeforeCommit();
    void acousticCacheWriteFailureCanBeRetried();
    void acousticCacheHitRetriesAfterModelInvalidation();
    void cacheCleanupProtectsRestoredInference();
    void jsonCacheLookupRetriesAcrossModelReload_data();
    void jsonCacheLookupRetriesAcrossModelReload();
    void inferenceFailureAndCancellationAllowRetry_data();
    void inferenceFailureAndCancellationAllowRetry();
    void languageTasksKeepMixedResultsAligned();
    void clearingSingerResetsPronunciationAndPhonemes_data();
    void clearingSingerResetsPronunciationAndPhonemes();
    void builtInG2pConvertsDictionaryAndUnlistedWords();
    void builtInG2pKeepsConcurrentLyricsAligned_data();
    void builtInG2pKeepsConcurrentLyricsAligned();
    void twoWindowsFillLyricsConcurrently();
    void g2pConversionRecoversAfterInvalidRoute();
    void publicAudioPathUpdatesPrepareCommitAndUndo_data();
    void publicAudioPathUpdatesPrepareCommitAndUndo();

    void clipInferenceResultsRespectEditSession_data();

    void clipInferenceResultsRespectEditSession();
    void modelInferenceWaitsForEditingBeforeApplying_data();
    void modelInferenceWaitsForEditingBeforeApplying();
    void editingParametersRestartsOnlyDependentInference_data();
    void editingParametersRestartsOnlyDependentInference();
    void queuedCacheProbeCannotRestoreAudioAfterAnEdit_data();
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
