#pragma once

#include <QObject>

#include <QtTest/QTest>
#include <lite/ProjectModel/InferenceData/InferSpeakerMix.h>

InferSpeakerMix twoSpeakerMix(const QString &first = QStringLiteral("S1"),
                              const QString &second = QStringLiteral("S2"));

class VoiceAndInferenceTests final : public QObject {
    Q_OBJECT

private slots:
    void audioSlicingBoundariesAndResampling();
    void extractedMidiNoteTiming_data();
    void extractedMidiNoteTiming();
    void extractedMidiNoteTimingAcrossTempoChanges();
    void extractorProgressHandlesInvalidFractions();
    void speakerMixWeightConversions();
    void speakerMixWeightInterpolation_data();
    void speakerMixWeightInterpolation();
    void speakerMixOverlappingSplitResolution();
    void speakerMixNormalizeSpeakerMixData();
    void speakerMixDynamicStatePredicates();
    void speakerMixStaticAndFixedInferenceMix();
    void speakerMixDynamicInferenceMix();
    void voiceContextNotificationsContainAtomicBeforeAndAfter();
    void languageCompatibilityRoutesAndConflicts();
    void dominantLanguagePicksTheRoutableMajority();
    void voiceChangeClearsStaleInferenceErrors();
    void knownEmptyConversionRoutesAreReported();
    void voiceContextInheritanceOnlyChangePreservesInferenceInput();
    void voiceContextInheritedClipsFollowTrackWhileOwnVoiceRemains();
    void voiceContextSpeakerMetadataCopiesAreIndependent();
    void voiceContextSingerCapabilityCopiesAreIndependent();
    void inputConversionPieceSpeakerMix_data();
    void inputConversionPieceSpeakerMix();
    void inputConversionTrimsReservedLyrics_data();
    void inputConversionTrimsReservedLyrics();
    void inputConversionWordSpeakerMapping_data();
    void inputConversionWordSpeakerMapping();
    void inputConversionFrameSpeakerMapping_data();
    void inputConversionFrameSpeakerMapping();
    void inputConversionParameterRetake_data();
    void inputConversionParameterRetake();
    void inputConversionVocoderPitchStaysHostOnlyAndAffectsCacheKey();
    void inputConversionPhonemeTone_data();
    void inputConversionPhonemeTone();
    void inputConversionPhonemeSpeakerMixUsesMappedWeights();
    void inputWordsKeepSlursAndPreutteranceAcrossGaps_data();
    void inputWordsKeepSlursAndPreutteranceAcrossGaps();
    void inputConversionAvailableSpeakersFillEmptyMix_data();
    void inputConversionAvailableSpeakersFillEmptyMix();
    void inputConversionAvailableMixIsPreserved();
    void inputConversionUnavailableSourcesAreRemoved();
    void inputConversionUnusableMixFallsBackToAvailableSpeaker_data();
    void inputConversionUnusableMixFallsBackToAvailableSpeaker();
    void inputConversionUnavailablePrimaryIsReplaced();
    void inputConversionUnavailableFallbackIsReplaced_data();
    void inputConversionUnavailableFallbackIsReplaced();
    void inputConversionUnresolvedSpeakerMetadataPreservesInput_data();
    void inputConversionUnresolvedSpeakerMetadataPreservesInput();
    void inputConversionSurvivingMixCurvesAreRenormalized();
    void singerSessionCacheRetainsOnlySelectedSingers();
    void singerSessionCacheLatestRetainedIdentifiers();
    void singerSessionCacheRefreshPreservesSelection();
    void singerSessionCacheRejectsInvalidatedFactoryResults_data();
    void singerSessionCacheRejectsInvalidatedFactoryResults();
    void singerSessionCacheActiveCallerAndStaleReplacement();
    void singerSessionCacheLeastRecentlyUsedEviction();
    void singerSessionCacheIdleEvictionAndActiveReuse();
    void singerSessionCacheRejectsStaleRetentionSnapshot();
    void inferCacheScanAndClean();
    void inferCacheClearRegisteredFiles();
};
