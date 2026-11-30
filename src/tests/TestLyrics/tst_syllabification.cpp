#include "tst_lyrics.h"

#include "Modules/Inference/Models/InferInputNote.h"
#include "Modules/Inference/Models/InferInputBase.h"
#include "Modules/Inference/Models/GenericInferModel.h"
#include "Modules/Inference/Tasks/Syllabification.h"
#include "Modules/Inference/Utils/InferTaskHelper.h"
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"

#include <lite/MusicBase/Timeline.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/SingingClipSlicer/SingingClipSlicer.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>

#include <QCoreApplication>
#include <QtTest/QTest>
#include "../TestSupport/TestAssertions.h"
#include <QSignalSpy>
#include <QTextStream>

namespace {


    using TestSupport::expect;

    PhonemeName phone(const char *name, const bool onset) {
        PhonemeName result;
        result.language = "eng";
        result.name = QString::fromLatin1(name);
        result.isOnset = onset;
        return result;
    }

    QList<PhonemeName> internationalPhones() {
        return {
            phone("ih", true), phone("n", false), phone("t", true),  phone("er", true),
            phone("n", false), phone("ae", true), phone("sh", true),
        };
    }

    void configureNote(Note &note, const int start, const QString &lyric) {
        note.setLocalStart(start);
        note.setLength(480);
        note.setLyric(lyric);
    }

    void testRanges() {
        const auto phones = internationalPhones();
        const auto ranges =
            Syllabification::phonemeRangesForNotes({"international+", "+", "++"}, phones);
        expect(ranges.size() == 3, "one range is returned for every note");
        expect(ranges.at(0).start == 0 && ranges.at(0).count == 3,
               "a trailing syllabification symbol assigns two syllables to the word root");
        expect(ranges.at(1).start == 3 && ranges.at(1).count == 2,
               "the first syllabification note consumes one syllable");
        expect(ranges.at(2).start == 5 && ranges.at(2).count == 2,
               "the last syllabification note greedily consumes all remaining syllables");

        const auto withSlur =
            Syllabification::phonemeRangesForNotes({"international+", "-", "+", "++"}, phones);
        expect(withSlur.at(1).count == 0 && withSlur.at(2).start == 3,
               "slur notes do not consume a syllable");

        const auto single = Syllabification::phonemeRangesForNotes({"international+"}, phones);
        expect(single.at(0).count == phones.size(),
               "a word without syllabification notes retains every phoneme on its root");
    }

    void testSlicerSyllableAssignment() {
        const auto check = [](const QStringList &lyrics, const QList<PhonemeName> &rootPhones,
                              const bool accepted) {
            QList<Note *> notes;
            for (int i = 0; i < lyrics.size(); ++i) {
                auto *note = new Note;
                configureNote(*note, 960 + i * 480, lyrics.at(i));
                if (!note->isSlur() && !note->isSyllabification())
                    note->setPhonemeNameSeq(Note::Original,
                                            i == 0 ? rootPhones
                                                   : QList{phone("dh", false), phone("eh", true)});
                notes.append(note);
            }
            SingingClip clip(notes);
            const auto segments = SingingClipSlicer::slice(Timeline{}, notes).segments;
            if (accepted != !segments.isEmpty()) {
                QTextStream(stderr)
                    << "Unexpected syllable assignment validity: " << lyrics.join(' ') << Qt::endl;
                QFAIL(qPrintable(QStringLiteral("Unexpected syllable assignment: ") +
                                 lyrics.join(' ')));
            }
        };

        const QList mono{phone("hh", false), phone("ay", true)};
        const QList disyllabic{phone("hh", false), phone("eh", true), phone("l", false),
                               phone("ow", true)};
        check({QString::fromUtf8("你"), "+", QString::fromUtf8("好")},
              {phone("n", false), phone("i", true)}, false);
        check({"hi", "+", "there"}, mono, false);
        check({"hi", "+"}, mono, false);
        check({"hi", "++", "there"}, mono, false);
        check({"hi", "-", "+", "there"}, mono, false);
        check({"hello+", "+", "there"}, disyllabic, false);
        check({"hello", "+", "+", "there"}, disyllabic, false);
        check({"hi", "-", "there"}, mono, true);
        check({"hello", "+", "there"}, disyllabic, true);
        check({"hello", "-", "+", "there"}, disyllabic, true);
        check({"hello", "++", "there"}, disyllabic, true);
        check({"international+", "-", "+", "++", "there"}, internationalPhones(), true);
        check({"international", "+", "there"}, internationalPhones(), true);
    }

    void testSkippedRangeChangeNotifiesEvenWhenErrorsMatch() {
        auto *root = new Note;
        configureNote(*root, 960, "hello");
        root->setPhonemeNameSeq(Note::Original,
                                {phone("hh", false), phone("eh", true), phone("ow", true)});
        auto *empty = new Note;
        configureNote(*empty, 1440, "??");
        auto *tail = new Note;
        configureNote(*tail, 1920, "there");
        tail->setPhonemeNameSeq(Note::Original, {phone("dh", false), phone("eh", true)});
        SingingClip clip({root, empty, tail});
        clip.reSegment(Timeline{});
        expect(clip.skippedPhraseRanges().size() == 1,
               "the skipped phrase is reported before the extent changes");

        QSignalSpy errorsChanged(&clip, &SingingClip::noteInferenceErrorsChanged);
        // The same note stays the culprit, so only the skipped extent changes.
        tail->setLength(960);
        clip.reSegment(Timeline{});
        expect(clip.skippedPhraseRanges().size() == 1 &&
                   clip.skippedPhraseRanges().first().second == tail->localStart() + 960,
               "the skipped extent follows the phrase");
        expect(errorsChanged.count() == 1,
               "a skipped-range-only change must still notify the views");
    }
    void testSlicerAssignmentRecovery() {
        auto *root = new Note;
        configureNote(*root, 960, "hello");
        root->setPhonemeNameSeq(Note::Original,
                                {phone("hh", false), phone("eh", true), phone("ow", true)});
        auto *continuation = new Note;
        configureNote(*continuation, 1440, "+");
        auto *nextRoot = new Note;
        configureNote(*nextRoot, 1920, "there");
        nextRoot->setPhonemeNameSeq(Note::Original, {phone("dh", false), phone("eh", true)});
        SingingClip clip({root, continuation, nextRoot});
        const Timeline timeline;
        clip.reSegment(timeline);
        expect(clip.pieces().size() == 1, "a valid syllable assignment creates an inference piece");

        root->setPhonemeNameSeq(Note::Edited, {phone("hh", false), phone("ay", true)});
        const auto invalidated = clip.reSegment(timeline);
        expect(clip.pieces().isEmpty() && invalidated.removedPieceIds.size() == 1,
               "edited phonemes that exhaust syllables remove the existing inference piece");

        root->setPhonemeNameSeq(Note::Edited, {});
        clip.reSegment(timeline);
        expect(clip.pieces().size() == 1, "resetting phonemes restores a valid assignment");

        continuation->setLocalStart(1500);
        continuation->setLength(420);
        clip.reSegment(timeline);
        expect(clip.pieces().isEmpty(), "a detached assignment note cannot borrow root syllables");
        continuation->setLocalStart(1440);
        continuation->setLength(480);
        clip.reSegment(timeline);
        expect(clip.pieces().size() == 1, "reconnecting an assignment note restores inference");

        root->setPhonemeNameSeq(Note::Edited, {phone("hh", false), phone("ay", true)});
        continuation->setLyric("-");
        clip.reSegment(timeline);
        expect(clip.pieces().size() == 1, "replacing an exhausted assignment with a slur is valid");

        continuation->setLyric("+");
        nextRoot->setLocalStart(4800);
        clip.reSegment(timeline);
        expect(clip.pieces().size() == 1 && clip.pieces().first()->notes == QList{nextRoot},
               "an invalid assignment does not suppress a separate valid phrase");
    }

    void testStorageAndInferenceRoundTrip() {
        const auto phones = internationalPhones();
        QList<NoteInferenceSnapshot> snapshots(3);
        snapshots[0].lyric = "international+";
        snapshots[1].lyric = "+";
        snapshots[2].lyric = "++";

        QList<PhonemeNameResult> fetched(3);
        fetched[0].phonemeNames = phones;
        fetched[0].success = true;
        fetched[1].phonemeNames = {phone("stale", true)};
        fetched[2].phonemeNames = {phone("stale", true)};
        Syllabification::keepPhonemesOnWordRoots(snapshots, fetched);
        expect(fetched.at(0).phonemeNames == phones,
               "the fetched sequence stays intact on the word root");
        expect(fetched.at(1).phonemeNames.isEmpty() && fetched.at(2).phonemeNames.isEmpty(),
               "syllabification notes never retain fetched phonemes");

        Note root;
        configureNote(root, 0, "international+");
        Phonemes rootPhonemes;
        rootPhonemes.nameSeq.edited = phones;
        rootPhonemes.offsetSeq.edited = {-100, 0, 100, 500, 900, 1000, 1500};
        root.setPhonemes(rootPhonemes);
        Note syllabificationNote;
        configureNote(syllabificationNote, 480, "+");
        Note doubleSyllabificationNote;
        configureNote(doubleSyllabificationNote, 960, "++");

        QList<InferInputNote> inferenceNotes{InferInputNote(root),
                                             InferInputNote(syllabificationNote),
                                             InferInputNote(doubleSyllabificationNote)};
        const QStringList lyrics{root.lyric(), syllabificationNote.lyric(),
                                 doubleSyllabificationNote.lyric()};
        const Timeline timeline;
        Syllabification::distributeForInference(lyrics, inferenceNotes, timeline, 0);

        expect(inferenceNotes.at(0).phonemeNames.size() == 3 &&
                   inferenceNotes.at(1).phonemeNames.size() == 2 &&
                   inferenceNotes.at(2).phonemeNames.size() == 2,
               "the inference snapshot receives the syllabified phoneme ranges");
        expect(inferenceNotes.at(0).phonemeOffsets == QList<int>({-100, 0, 100}) &&
                   inferenceNotes.at(1).phonemeOffsets == QList<int>({0, 400}) &&
                   inferenceNotes.at(2).phonemeOffsets == QList<int>({0, 500}),
               "stored word offsets become note-relative inference offsets");

        const auto stored = Syllabification::collectForStorage(lyrics, inferenceNotes, timeline, 0);
        expect(stored.at(0) == rootPhonemes.offsetSeq.edited,
               "distributed offsets merge back into the complete word root sequence");
        expect(stored.at(1).isEmpty() && stored.at(2).isEmpty(),
               "syllabification notes receive no persisted offsets");
    }

    void testDetachedSyllabificationNotesStayOrphaned() {
        Note root;
        configureNote(root, 0, "international+");
        Phonemes rootPhonemes;
        rootPhonemes.nameSeq.edited = internationalPhones();
        rootPhonemes.offsetSeq.edited = {-100, 0, 100, 500, 900, 1000, 1500};
        root.setPhonemes(rootPhonemes);
        Note syllabificationNote;
        configureNote(syllabificationNote, 600, "+");
        Note doubleSyllabificationNote;
        configureNote(doubleSyllabificationNote, 1080, "++");

        QList<InferInputNote> inferenceNotes{InferInputNote(root),
                                             InferInputNote(syllabificationNote),
                                             InferInputNote(doubleSyllabificationNote)};
        const QStringList lyrics{root.lyric(), syllabificationNote.lyric(),
                                 doubleSyllabificationNote.lyric()};
        const Timeline timeline;
        Syllabification::distributeForInference(lyrics, inferenceNotes, timeline, 0);

        expect(inferenceNotes.at(0).phonemeNames == rootPhonemes.nameSeq.edited &&
                   inferenceNotes.at(1).phonemeNames.isEmpty() &&
                   inferenceNotes.at(2).phonemeNames.isEmpty(),
               "detached syllabification notes do not consume root phonemes");
        const auto stored = Syllabification::collectForStorage(lyrics, inferenceNotes, timeline, 0);
        expect(stored.at(0) == rootPhonemes.offsetSeq.edited && stored.at(1).isEmpty() &&
                   stored.at(2).isEmpty(),
               "detached syllabification notes do not merge offsets into the root");
    }

    void testBuildWordsRejectsPendingOffsets() {
        Note note;
        configureNote(note, 0, "word");
        Phonemes phonemes;
        phonemes.nameSeq.edited = {phone("w", true), phone("er", false)};
        note.setPhonemes(phonemes);

        InferInputBase input;
        input.notes = {InferInputNote(note)};
        expect(InferTaskHelper::buildWords(input, true).isEmpty(),
               "word construction waits for phoneme offsets to match phoneme names");
    }

    void testReservedPhonemesMakeRests() {
        Note breath;
        configureNote(breath, 0, "AP");
        Note declared;
        configureNote(declared, 480, "br");
        expect(InferInputNote(breath).isRest,
               "a forced reserved phoneme makes a rest without a singer");
        expect(!InferInputNote(declared).isRest,
               "a phoneme not declared by the singer configuration is sung as a lyric");
        const auto reserved = ReservedPhonemes::forced() + QSet<QString>{QStringLiteral("br")};
        expect(InferInputNote(declared, reserved).isRest,
               "a reserved phoneme declared by the singer configuration makes a rest");
        const auto merged = lite::synthrt::withForcedReservedPhonemes({"br", "AP"});
        expect(merged == std::vector<std::string>({"SP", "AP", "br"}),
               "the forced reserved phonemes come first and the union holds each phoneme once");
    }

    void testEditingEligibility() {
        Note word;
        configureNote(word, 0, "word");
        Note slur;
        configureNote(slur, 480, "-");
        Note syllabificationNote;
        configureNote(syllabificationNote, 960, "++");
        Note breath;
        configureNote(breath, 1440, "AP");
        Note pause;
        configureNote(pause, 1920, " SP ");
        expect(word.canEditPhonemes(), "ordinary notes can edit phonemes");
        expect(!slur.canEditPhonemes() && !syllabificationNote.canEditPhonemes(),
               "slur and syllabification notes cannot edit phonemes");
        expect(!breath.canEditPhonemes() && !pause.canEditPhonemes(),
               "AP and SP notes cannot edit phonemes");

        auto *marker = new Note;
        configureNote(*marker, 960, "BR");
        SingingClip clip({marker});
        SingerInfo singer;
        SingerCapabilitySummary capability;
        capability.reservedPhonemes = {QStringLiteral("BR")};
        singer.setCapability(capability);
        clip.setTrackSingerAndSpeakerInfo(singer, {});
        expect(!marker->canEditPhonemes(), "a singer's reserved marker cannot edit phonemes");
        const auto sliced = SingingClipSlicer::slice(Timeline{}, clip.notes().toList());
        expect(sliced.segments.size() == 1, "a reserved marker needs no generated phonemes");
        if (!sliced.segments.isEmpty()) {
            expect(sliced.segments.first().paddingStartMs == 0 &&
                       sliced.segments.first().paddingEndMs == 0,
                   "a reserved marker gets no artificial SP padding");
        }
        clip.setTrackSingerAndSpeakerInfo({}, {});
        expect(marker->canEditPhonemes(), "reserved markers belong to the selected singer");
    }

    void testRelativeTimingChangeInvalidatesEditedOffsets() {
        auto root = new Note;
        configureNote(*root, 0, "international+");
        Phonemes rootPhonemes;
        rootPhonemes.nameSeq.edited = internationalPhones();
        rootPhonemes.offsetSeq.edited = {0, 100, 200, 500, 900, 1000, 1500};
        root->setPhonemes(rootPhonemes);
        auto syllabificationNote = new Note;
        configureNote(*syllabificationNote, 480, "+");
        auto doubleSyllabificationNote = new Note;
        configureNote(*doubleSyllabificationNote, 960, "++");
        SingingClip clip({root, syllabificationNote, doubleSyllabificationNote});

        auto previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip);
        clip.removeNote(syllabificationNote);
        syllabificationNote->setLocalStart(600);
        clip.insertNote(syllabificationNote);
        const auto resetRecords =
            SingingClipPhonemeNormalizer::normalizeEditedOffsets(clip, previousWordStates);
        expect(resetRecords.size() == 1 && resetRecords.first().note == root &&
                   !root->phonemeOffsetSeq().isEdited(),
               "moving one syllabification note invalidates root-relative edited offsets");

        SingingClipPhonemeNormalizer::restoreEditedOffsets(resetRecords);
        clip.removeNote(syllabificationNote);
        syllabificationNote->setLocalStart(480);
        clip.insertNote(syllabificationNote);
        previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip);
        for (const auto note :
             QList<Note *>{root, syllabificationNote, doubleSyllabificationNote}) {
            clip.removeNote(note);
            note->setLocalStart(note->localStart() + 120);
            clip.insertNote(note);
        }
        const auto unchangedRecords =
            SingingClipPhonemeNormalizer::normalizeEditedOffsets(clip, previousWordStates);
        expect(unchangedRecords.isEmpty() && root->phonemeOffsetSeq().isEdited(),
               "moving the complete word preserves relative edited offsets");

        previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip);
        clip.removeNote(syllabificationNote);
        const auto membershipRecords =
            SingingClipPhonemeNormalizer::normalizeEditedOffsets(clip, previousWordStates);
        expect(membershipRecords.size() == 1 && membershipRecords.first().note == root &&
                   !root->phonemeOffsetSeq().isEdited(),
               "removing a syllabification note invalidates the word root offsets");
        SingingClipPhonemeNormalizer::restoreEditedOffsets(membershipRecords);
        clip.insertNote(syllabificationNote);

        previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip);
        auto changedPhonemes = root->phonemes();
        changedPhonemes.nameSeq.edited[3].isOnset = false;
        root->setPhonemes(changedPhonemes);
        const auto onsetChangeRecords =
            SingingClipPhonemeNormalizer::normalizeEditedOffsets(clip, previousWordStates);
        expect(onsetChangeRecords.size() == 1 && onsetChangeRecords.first().note == root &&
                   !root->phonemeOffsetSeq().isEdited(),
               "changing onset markers invalidates word root offsets");
    }

    void testTempoAwareWordState() {
        auto root = new Note;
        configureNote(*root, 0, "international+");
        Phonemes rootPhonemes;
        rootPhonemes.nameSeq.edited = internationalPhones();
        rootPhonemes.offsetSeq.edited = {0, 100, 200, 500, 900, 1000, 1500};
        root->setPhonemes(rootPhonemes);
        auto syllabificationNote = new Note;
        configureNote(*syllabificationNote, 480, "+");
        auto doubleSyllabificationNote = new Note;
        configureNote(*doubleSyllabificationNote, 960, "++");
        SingingClip clip({root, syllabificationNote, doubleSyllabificationNote});

        Timeline timeline;
        timeline.addTempo({960, 60.0});
        auto previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip, timeline);
        clip.setStart(720);
        const auto movedRecords = SingingClipPhonemeNormalizer::normalizeEditedOffsets(
            clip, previousWordStates, timeline);
        expect(movedRecords.size() == 1 && movedRecords.first().note == root &&
                   !root->phonemeOffsetSeq().isEdited(),
               "moving a complete word across a tempo boundary invalidates millisecond offsets");

        SingingClipPhonemeNormalizer::restoreEditedOffsets(movedRecords);
        previousWordStates = SingingClipPhonemeNormalizer::captureWordStates(clip, timeline);
        timeline.addTempo({1200, 90.0});
        const auto tempoRecords = SingingClipPhonemeNormalizer::normalizeEditedOffsets(
            clip, previousWordStates, timeline);
        expect(tempoRecords.size() == 1 && tempoRecords.first().note == root &&
                   !root->phonemeOffsetSeq().isEdited(),
               "tempo changes inside a stationary word invalidate millisecond offsets");
    }

    Note *makeWordRoot(const int start, const QString &lyric, const QList<int> &originalOffsets,
                       const bool edited = false, const QList<int> &editedOffsets = {}) {
        auto *note = new Note;
        configureNote(*note, start, lyric);
        Phonemes phonemes;
        phonemes.offsetSeq.original = originalOffsets;
        if (edited)
            phonemes.offsetSeq.edited = editedOffsets;
        note->setPhonemes(phonemes);
        return note;
    }

    void testCascadeResetClosure() {
        // A (tick 0, 500ms) owns phonemes ending at ~432 tick (450ms);
        // B's first phoneme edited to -350ms takes it to ~144 tick, inside A.
        auto *a = makeWordRoot(0, "A", {100, 300, 450});
        auto *b = makeWordRoot(480, "B", {0, 200, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.edited = {-350, 200, 400};
        b->setPhonemes(bPhonemes);
        SingingClip clip({a, b});

        Timeline timeline;
        const auto closure =
            SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a}, timeline);

        expect(closure.contains(a) && closure.contains(b),
               "cascade closure includes the selected root and the overlapping right neighbor");
        expect(closure.size() == 2, "cascade closure has exactly two words");
    }

    void testCascadeResetStopsWithoutOverlap() {
        // B's first phoneme stays after A's restored last phoneme (~432 tick)
        auto *a = makeWordRoot(0, "A", {100, 300, 450});
        auto *b = makeWordRoot(480, "B", {0, 200, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.edited = {80, 200, 400}; // inside B, not past A
        b->setPhonemes(bPhonemes);
        SingingClip clip({a, b});
        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.size() == 1 && closure.first() == a,
               "right neighbor that does not overlap is not added to the closure");
    }

    void testCascadeResetOnlyEdited() {
        // B has only a baseline, no edited offsets — resetting A must not touch it
        auto *a = makeWordRoot(0, "A", {100, 300, 450});
        auto *b = makeWordRoot(480, "B", {-350, 200, 400});
        SingingClip clip({a, b});
        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.size() == 1 && closure.first() == a,
               "unedited right neighbor with a negative baseline offset is left alone");
    }

    void testCascadeResetMultiStep() {
        // A→B→C chain: B overlaps A's restored last, C overlaps B's restored last
        auto *a = makeWordRoot(0, "A", {100, 450});
        auto *b = makeWordRoot(480, "B", {0, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.edited = {-600, 400}; // dragged deep into A (~0 tick)
        b->setPhonemes(bPhonemes);
        auto *c = makeWordRoot(960, "C", {0, 300});
        Phonemes cPhonemes = c->phonemes();
        cPhonemes.offsetSeq.edited = {-650, 300}; // dragged into B (~336 tick)
        c->setPhonemes(cPhonemes);
        SingingClip clip({a, b, c});
        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.contains(a) && closure.contains(b) && closure.contains(c),
               "multi-word cascade propagates rightward across three words");
    }

    void testCascadeResetStopsAtGap() {
        auto *a = makeWordRoot(0, "A", {100, 450});
        auto *b = makeWordRoot(960, "B", {0, 200, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.edited = {-500, 200, 400}; // even a deep drag cannot cross the gap
        b->setPhonemes(bPhonemes);
        SingingClip clip({a, b});
        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.size() == 1 && closure.first() == a,
               "neighbor behind a gap never enters the closure");
    }

    void testCascadeResetWordEndThroughMembers() {
        // Slur / syllabification members have no edit eligibility: they neither
        // form a residual word nor break the word chain, so B (next editable root)
        // is compared directly against A.
        auto *a = makeWordRoot(0, "A", {100, 470});
        auto *member = makeWordRoot(480, "-", {}, false, {}); // A + one slur
        auto *syllab = makeWordRoot(960, "+", {}, false, {}); // then syllabification
        auto *b = makeWordRoot(1440, "B", {0, 200, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.original = {0, 200, 400};
        bPhonemes.offsetSeq.edited = {-1200, 200, 400}; // dragged deep into A (~288 tick)
        b->setPhonemes(bPhonemes);
        SingingClip clip({a, member, syllab, b});

        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.size() == 2 && closure.contains(b),
               "members are skipped; B overlaps A via the last-phoneme criterion");
    }

    void testCascadeResetSkippedWithoutBaseline() {
        auto *a = makeWordRoot(0, "A", {100, 400, 700});
        auto *b = makeWordRoot(480, "B", {0, 200, 400});
        Phonemes bPhonemes = b->phonemes();
        bPhonemes.offsetSeq.original = {}; // no baseline (external dspx single-layer)
        bPhonemes.offsetSeq.edited = {-350, 200, 400};
        b->setPhonemes(bPhonemes);
        SingingClip clip({a, b});
        const auto closure = SingingClipPhonemeNormalizer::collectCascadeResetRoots(clip, {a});
        expect(closure.size() == 1 && closure.first() == a,
               "word without a baseline is never added to the closure");
    }
    void testSlicerExclusionDiagnostics() {
        // Overlapping notes are all flagged and none survives the filter
        auto *first = new Note;
        configureNote(*first, 960, "hi");
        first->setPhonemeNameSeq(Note::Original, {phone("hh", false), phone("ay", true)});
        auto *overlapped = new Note;
        configureNote(*overlapped, 1000, "yo");
        overlapped->setPhonemeNameSeq(Note::Original, {phone("hh", false), phone("ow", true)});
        SingingClip overlapClip({first, overlapped});
        {
            const auto result = SingingClipSlicer::slice(Timeline{}, overlapClip.notes().toList());
            expect(result.segments.isEmpty(), "overlapping notes produce no segment");
            const auto expectedIds = QSet<int>{first->id(), overlapped->id()};
            auto reportedIds = QSet<int>();
            for (const auto &excluded : result.excludedNotes) {
                reportedIds.insert(excluded.noteId);
                expect(excluded.reason == NoteInferenceIssueReason::Overlapped,
                       "overlapping notes are reported with the Overlapped reason");
            }
            expect(reportedIds == expectedIds,
                   "both overlapping notes are reported as the exclusion root causes");
            expect(result.skippedPhraseRanges.size() == 1 &&
                       result.skippedPhraseRanges.first() ==
                           qMakePair(first->localStart(),
                                     overlapped->localStart() + overlapped->length()),
                   "the overlapped extent is reported as one skipped range");
        }

        // Missing phonemes are reported on the culprit, with the skipped range
        auto *root = new Note;
        configureNote(*root, 960, "hello");
        root->setPhonemeNameSeq(Note::Original,
                                {phone("hh", false), phone("eh", true), phone("ow", true)});
        auto *empty = new Note;
        configureNote(*empty, 1440, "??");
        auto *tail = new Note;
        configureNote(*tail, 1920, "there");
        tail->setPhonemeNameSeq(Note::Original, {phone("dh", false), phone("eh", true)});
        SingingClip clip({root, empty, tail});
        {
            const auto result = SingingClipSlicer::slice(Timeline{}, clip.notes().toList());
            expect(result.segments.isEmpty(), "a phrase with a missing-phoneme note is skipped");
            expect(result.excludedNotes.size() == 1 &&
                       result.excludedNotes.first().noteId == empty->id() &&
                       result.excludedNotes.first().reason == NoteInferenceIssueReason::MissingPhonemes,
                   "the note without phonemes is the reported root cause");
            expect(result.skippedPhraseRanges.size() == 1 &&
                       result.skippedPhraseRanges.first() ==
                           qMakePair(root->localStart(), tail->localStart() + tail->length()),
                   "the skipped phrase range spans the whole phrase");
        }

        // reSegment publishes the same diagnostics on the clip
        clip.reSegment(Timeline{});
        expect(clip.noteInferenceErrors().contains(empty->id()) &&
                   clip.noteInferenceErrors().value(empty->id()).reason ==
                       NoteInferenceIssueReason::MissingPhonemes,
               "reSegment publishes the per-note exclusion on the clip");
        expect(clip.skippedPhraseRanges().size() == 1,
               "reSegment publishes the skipped phrase range on the clip");

        // Editing the culprit clears its error before the next inference cycle
        clip.notifyNoteChanged(SingingClip::EditedWordPropertyChange, {empty});
        expect(!clip.noteInferenceErrors().contains(empty->id()),
               "editing a note clears its published inference error");

        // A phrase starting with a slur is invalid and reported on the first note
        auto *slurFirst = new Note;
        configureNote(*slurFirst, 960, "-");
        auto *next = new Note;
        configureNote(*next, 1440, "there");
        next->setPhonemeNameSeq(Note::Original, {phone("dh", false), phone("eh", true)});
        SingingClip slurClip({slurFirst, next});
        {
            const auto result = SingingClipSlicer::slice(Timeline{}, slurClip.notes().toList());
            expect(result.excludedNotes.size() == 1 &&
                       result.excludedNotes.first().noteId == slurFirst->id() &&
                       result.excludedNotes.first().reason ==
                           NoteInferenceIssueReason::FirstNoteInvalid,
                   "a phrase starting with a slur reports the slur note");
        }
    }
}

void LyricsTests::syllabificationRanges() {
    testRanges();
    testReservedPhonemesMakeRests();
}

void LyricsTests::syllabificationSlicerSyllableAssignment() {
    testSlicerSyllableAssignment();
}

void LyricsTests::syllabificationSkippedRangeChangeNotifies() {
    testSkippedRangeChangeNotifiesEvenWhenErrorsMatch();
}

void LyricsTests::syllabificationSlicerAssignmentRecovery() {
    testSlicerAssignmentRecovery();
}

void LyricsTests::syllabificationStorageAndInferenceRoundTrip() {
    testStorageAndInferenceRoundTrip();
}

void LyricsTests::syllabificationDetachedSyllabificationNotesStayOrphaned() {
    testDetachedSyllabificationNotesStayOrphaned();
}

void LyricsTests::syllabificationBuildWordsRejectsPendingOffsets() {
    testBuildWordsRejectsPendingOffsets();
}

void LyricsTests::syllabificationEditingEligibility() {
    testEditingEligibility();
}

void LyricsTests::syllabificationRelativeTimingChangeInvalidatesEditedOffsets() {
    testRelativeTimingChangeInvalidatesEditedOffsets();
}

void LyricsTests::syllabificationTempoAwareWordState() {
    testTempoAwareWordState();
}

void LyricsTests::syllabificationCascadeResetClosure() {
    testCascadeResetClosure();
}

void LyricsTests::syllabificationCascadeResetStopsWithoutOverlap() {
    testCascadeResetStopsWithoutOverlap();
}

void LyricsTests::syllabificationCascadeResetOnlyEdited() {
    testCascadeResetOnlyEdited();
}

void LyricsTests::syllabificationCascadeResetMultiStep() {
    testCascadeResetMultiStep();
}

void LyricsTests::syllabificationCascadeResetStopsAtGap() {
    testCascadeResetStopsAtGap();
}

void LyricsTests::syllabificationCascadeResetWordEndThroughMembers() {
    testCascadeResetWordEndThroughMembers();
}

void LyricsTests::syllabificationCascadeResetSkippedWithoutBaseline() {
    testCascadeResetSkippedWithoutBaseline();
}
