#pragma once

#include "../TestSupport/ProjectSnapshot.h"

#include <QObject>

class DocumentIOTests final : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void savePointBaseline();
    void importSequenceUndoRedoAndOwnership();
    void historyNamesFollowTranslator();
    void discardedSavedBranchCannotBecomeCleanThroughAddressReuse();
    void guardedTransition_data();
    void guardedTransition();
    void suggestedSavePath_data();
    void suggestedSavePath();
    void existingSavePathIsPreserved();
    void projectPathIdentity();
    void dirtyRevisionMustBeApprovedAgain();
    void initialUntitledSession();
    void newOpenAndImport();
    void importedAudioKeepsItsWindowOnTheEffectiveTimeline_data();
    void importedAudioKeepsItsWindowOnTheEffectiveTimeline();
    void commitObservers();
    void workflowBusyLeaseAcrossReplacement();
    void failureAndCancellationRollback();
    void saveAndSaveAs();
    void projectConflictsPreserveBothVersions();
    void saveRechecksTargetAndOwnershipAfterSerialization();
    void generationCleanup();
    void oldIdCollisionAndErrorPriority();
    void dspxAtomicWrite();
    void dspxSerializationFailurePreservesExistingFile();
    void midiAtomicWrite();
    void midiExportPreservesProjectTimingAndOptionalMetadata_data();
    void midiExportPreservesProjectTimingAndOptionalMetadata();
    void dspxTimelineValidationPreservesExistingModel_data();
    void dspxTimelineValidationPreservesExistingModel();
    void dspxRoundTripPreservesEditedPhrase();
    void dspxRoundTripPreservesEditedPhrase_data();
    void dspxPhonemeInterchangeRespectsExternalChanges();
    void dspxStandardSingerSourcesLoadNestedMixes_data();
    void dspxStandardSingerSourcesLoadNestedMixes();
    void audioPublicationOverwrite();
    void audioPublicationNoClobber();
    void audioPublicationRechecksEveryTargetBeforeReplacingAny();
    void audioPublicationRejectsAliases();
    void batchPreparationFailures();
    void selectionAndGeometry();
    void facadeCommitUndoRedo();
    void preparedBatchCommitBoundaries();
    void unnamedBackupIsRecoverableWithoutPath();
    void deletedOriginalFileKeepsRecordedPath();
    void unchangedFileIsNotOffered();
    void unchangedBaselineKeepsRecordedPath();
    void changedFileDetachesRecoveredPath();
    void backupWithoutBaselineDetachesRecoveredPath();
    void legacyRecoveryFingerprintCannotAuthorizeOverwrite();
    void restoringRechecksTheOriginalFileFingerprint();
    void hiddenBackupStillRequiresTheDeletionConfirmation();
    void pathOpenedElsewhereDetachesRecoveredPath();
    void unreadableBackupIsHiddenButKept();
    void unrecognizedMetadataPreservesOriginalFiles_data();
    void unrecognizedMetadataPreservesOriginalFiles();
    void scanBetweenSnapshotAndMetadataPublicationKeepsContent();
    void recoveryCleanupOnlyDeletesConfirmedSnapshots();
    void leftoverMetadataIsRemoved();
    void newerSnapshotOfTheSameSessionReplacesTheOlderBackup();
    void independentSessionsKeepBothBackupsForOneFile();
    void backupsWithoutSessionAreKeptForTheSameFile();
    void recoveryQuotaOnlyEvictsRecognizedBackups();
    void startupCleanupExcludesLiveAndAdoptedSnapshots();
    void expiredBackupIsRemoved();
};
