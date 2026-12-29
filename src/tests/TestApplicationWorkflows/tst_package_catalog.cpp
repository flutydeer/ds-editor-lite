#include "tst_application_workflows.h"

#include "Model/AppOptions/AppOptions.h"
#include "Model/AppModel/SingingClipPhonemeNormalizer.h"
#include "Modules/Inference/Models/InferInputBase.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/PackageManager/Tasks/GetInstalledPackagesTask.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include <lite/Tasking/TaskManager.h>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSemaphore>
#include <QtTest/QTest>

#include <algorithm>
#include <filesystem>
#include <atomic>
#include <future>
#include <chrono>
#include <stdexcept>

void ApplicationWorkflowTests::packageRefreshRecoversAfterFailedInitialization() {
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto roots = context->m_appOptions->general()->packageSearchPaths;
    const auto original = packageManager->installedPackages().successfulPackages;
    QVERIFY(!original.isEmpty());
    auto &engine = SynthrtEngine::instance();
    const auto before = engine.session().snapshot();
    QVERIFY(before);
    const SingletonRegistry::Scope isolated(SingletonRegistry::createContext());
    SingletonRegistry::add(&engine);
    enum class Session { Timeout, Throw, Ready };
    std::atomic<Session> mode = Session::Timeout;
    auto *manager = SingletonRegistry::create<PackageManager>(nullptr, [&] {
        if (mode == Session::Throw)
            throw std::runtime_error("Session wait failed");
        return mode == Session::Ready;
    });
    using Status = PackageManager::ModuleStatus;
    std::optional<Status> status;
    const auto cleanup = qScopeGuard([&] {
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 5000);
        SingletonRegistry::destroy(manager);
    });
    connect(manager, &PackageManager::moduleStatusChanged, manager,
            [&](Status value) { status = value; });
    QSignalSpy refreshed(manager, &PackageManager::packagesRefreshed);
    manager->initialize(roots);
    QTRY_VERIFY_WITH_TIMEOUT(status == Status::Error && taskManager->tasks().isEmpty(), 5000);
    QVERIFY(refreshed.isEmpty());
    QCOMPARE(engine.session().snapshot()->generation, before->generation);

    mode = Session::Throw;
    GetInstalledPackagesTask failed(roots);
    QVERIFY(!failed.result);
    QSignalSpy failedFinished(&failed, &Task::finished);
    static_cast<QRunnable &>(failed).run();
    QCOMPARE(failedFinished.size(), 1);
    QVERIFY(!failed.result);
    QCOMPARE(failed.status().runningStatus, TaskGlobal::Error);
    QCOMPARE(failed.result.getError().message, QStringLiteral("Session wait failed"));
    QCOMPARE(failed.status().message, failed.result.getError().message);
    QVERIFY(refreshed.isEmpty());

    mode = Session::Ready;
    GetInstalledPackagesTask canceled(roots);
    QSignalSpy canceledFinished(&canceled, &Task::finished);
    canceled.terminate();
    static_cast<QRunnable &>(canceled).run();
    QCOMPARE(canceledFinished.size(), 1);
    QVERIFY(!canceled.result);
    QCOMPARE(canceled.result.getError().type, GetInstalledPackagesErrorType::Canceled);
    QVERIFY(refreshed.isEmpty());

    const auto recovered = manager->refreshInstalledPackages(roots);
    QVERIFY2(recovered, qPrintable(recovered ? QString{} : recovered.getError().message));
    QCOMPARE(recovered.get().successfulPackages, original);
    QVERIFY(status == Status::Ready);
    QCOMPARE(refreshed.size(), 1);
    mode = Session::Timeout;
    const auto late = manager->refreshInstalledPackages(roots);
    QVERIFY(!late);
    QCOMPARE(late.getError().type, GetInstalledPackagesErrorType::SessionTimeout);
    QVERIFY(status == Status::Ready);
    QCOMPARE(manager->installedPackages().successfulPackages, original);
    QCOMPARE(refreshed.size(), 1);
}

void ApplicationWorkflowTests::packageRefreshReportsThrowingCommitGate() {
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto original = packageManager->installedPackages().successfulPackages;
    const auto before = SynthrtEngine::instance().session().snapshot();
    QVERIFY(before);
    QSignalSpy refreshed(packageManager, &PackageManager::packagesRefreshed);
    auto failures = std::make_shared<QList<Automation::AutomationErrorCode>>();
    const auto accepted = runtime().packages().refreshPackages(
        {.source = Automation::InvocationSource::InternalAutomation},
        [failures](auto result) {
            if (!result)
                failures->append(result.getError().code);
        },
        {}, []() -> bool { throw std::runtime_error("Commit failed"); });
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    QTRY_COMPARE_WITH_TIMEOUT(failures->size(), 1, 5000);
    QCOMPARE(failures->first(), Automation::AutomationErrorCode::IoError);
    QCOMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QCOMPARE(packageManager->installedPackages().successfulPackages, original);
    QCOMPARE(SynthrtEngine::instance().session().snapshot()->generation, before->generation);
    QVERIFY(refreshed.isEmpty());
}

void ApplicationWorkflowTests::packageRefreshPreservesCatalogAndReportsInvalidRoots() {
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto originalPaths = context->m_appOptions->general()->packageSearchPaths;
    const auto original = packageManager->installedPackages();
    QVERIFY(!original.successfulPackages.isEmpty());
    SingerInfo singer;
    for (const auto &package : original.successfulPackages) {
        if (!package.singers().isEmpty()) {
            singer = package.singers().first();
            break;
        }
    }
    QVERIFY(!singer.isEmpty());
    QSignalSpy refreshed(packageManager, &PackageManager::packagesRefreshed);
    QTemporaryDir emptyDirectory;
    QVERIFY(emptyDirectory.isValid());
    {
        const auto restore = qScopeGuard([&] {
            const auto result = packageManager->refreshInstalledPackages(originalPaths);
            QVERIFY2(result, qPrintable(result ? QString{} : result.getError().message));
        });
        const auto missingRoot = emptyDirectory.filePath(QStringLiteral("missing"));
        const auto invalidPackage = emptyDirectory.filePath(QStringLiteral("broken@1.0.0"));
        QVERIFY(QDir().mkpath(invalidPackage));
        {
            QFile manifest(QDir(invalidPackage).filePath(QStringLiteral("desc.json")));
            QVERIFY(manifest.open(QIODevice::WriteOnly));
            QCOMPARE(manifest.write("invalid manifest"), qint64(16));
        }
        const auto before = runtime().documentVersion();
        const auto *undo = historyManager->nextUndoEntry();
        const auto inaccessible = packageManager->refreshInstalledPackages({missingRoot});
        QVERIFY(!inaccessible);
        QCOMPARE(packageManager->installedPackages().successfulPackages,
                 original.successfulPackages);
        QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
        QVERIFY(refreshed.isEmpty());
        auto searchPaths = originalPaths;
        searchPaths.append(missingRoot);
        searchPaths.append(emptyDirectory.path());
        const auto partial = packageManager->refreshInstalledPackages(searchPaths);
        QVERIFY2(partial, qPrintable(partial ? QString{} : partial.getError().message));
        QCOMPARE(partial.get().successfulPackages, original.successfulPackages);
        const auto &failures = partial.get().failedPackages;
        for (const auto &path : {missingRoot, invalidPackage}) {
            const auto failed =
                std::find_if(failures.cbegin(), failures.cend(), [&](const auto &failure) {
                    return QDir::fromNativeSeparators(failure.path) == path ||
                           QDir::fromNativeSeparators(failure.reason).contains(path);
                });
            QVERIFY2(failed != failures.cend(), qPrintable(path));
            QVERIFY(!failed->reason.isEmpty());
        }
        QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        QCOMPARE(refreshed.size(), 1);
        refreshed.clear();
        QVERIFY(QDir().mkdir(missingRoot));
        const auto sessionBefore = SynthrtEngine::instance().session().snapshot();
        QVERIFY(sessionBefore);
        const auto canceled =
            packageManager->refreshInstalledPackages({missingRoot}, [] { return false; });
        QVERIFY2(canceled, qPrintable(canceled ? QString{} : canceled.getError().message));
        QVERIFY(canceled.get().successfulPackages.isEmpty());
        QCOMPARE(packageManager->installedPackages().successfulPackages,
                 original.successfulPackages);
        QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
        QVERIFY(refreshed.isEmpty());
        const auto sessionAfter = SynthrtEngine::instance().session().snapshot();
        QVERIFY(sessionAfter);
        QCOMPARE(sessionAfter->generation, sessionBefore->generation);
        QCOMPARE(sessionAfter->catalogFingerprint, sessionBefore->catalogFingerprint);
    }
    QCOMPARE(refreshed.size(), 1);
    QCOMPARE(packageManager->installedPackages().successfulPackages, original.successfulPackages);
    QCOMPARE(packageManager->installedPackages().failedPackages.size(),
             original.failedPackages.size());
    QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
    QTRY_VERIFY(taskManager->tasks().isEmpty());

    enum class LeadingScan { Commit, Cancel, Throw, DifferentRoot };
    QTemporaryDir other;
    QVERIFY(other.isValid());
    for (const auto scan : {LeadingScan::Commit, LeadingScan::Cancel, LeadingScan::Throw,
                            LeadingScan::DifferentRoot}) {
        refreshed.clear();
        const auto before = runtime().documentVersion();
        const auto contentBefore = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *undoBefore = historyManager->nextUndoEntry();
        const auto sessionBefore = SynthrtEngine::instance().session().snapshot();
        QVERIFY(sessionBefore);
        QSemaphore leadingAdmitted;
        QSemaphore releaseLeading;
        QSemaphore followerStarted;
        std::atomic_int followerCommits = 0;
        using RefreshResult = decltype(packageManager->refreshInstalledPackages(originalPaths));
        const auto leadingPaths =
            scan == LeadingScan::DifferentRoot ? QStringList{other.path()} : originalPaths;
        auto followingPaths = originalPaths;
        followingPaths.first().append(QStringLiteral("/."));
        std::future<RefreshResult> leading;
        std::future<RefreshResult> following;
        const auto releaseWorkers = qScopeGuard([&] {
            releaseLeading.release();
            if (leading.valid())
                leading.wait();
            if (following.valid())
                following.wait();
        });
        leading = std::async(std::launch::async, [&] {
            return packageManager->refreshInstalledPackages(leadingPaths, [&] {
                leadingAdmitted.release();
                releaseLeading.acquire();
                if (scan == LeadingScan::Throw)
                    throw std::runtime_error("Commit failed");
                return scan != LeadingScan::Cancel;
            });
        });
        QVERIFY(leadingAdmitted.tryAcquire(1, 5000));
        following = std::async(std::launch::async, [&] {
            followerStarted.release();
            return packageManager->refreshInstalledPackages(followingPaths, [&] {
                ++followerCommits;
                return true;
            });
        });
        QVERIFY(followerStarted.tryAcquire(1, 5000));
        QVERIFY(following.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout);
        QCOMPARE(followerCommits.load(), 0);
        releaseLeading.release();
        QVERIFY(leading.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        QVERIFY(following.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        const auto first = leading.get();
        const auto second = following.get();
        QVERIFY2(second, qPrintable(second ? QString{} : second.getError().message));
        if (scan == LeadingScan::Throw) {
            QVERIFY(!first);
            QCOMPARE(first.getError().message, QStringLiteral("Commit failed"));
        } else {
            QVERIFY2(first, qPrintable(first ? QString{} : first.getError().message));
            if (scan == LeadingScan::Commit)
                QCOMPARE(first.get().successfulPackages, original.successfulPackages);
            else
                QVERIFY(first.get().successfulPackages.isEmpty());
        }
        QCOMPARE(second.get().successfulPackages, original.successfulPackages);
        QCOMPARE(followerCommits.load(), 1);
        QTRY_COMPARE(refreshed.size(), scan == LeadingScan::DifferentRoot ? 2 : 1);
        QCOMPARE(packageManager->installedPackages().successfulPackages,
                 original.successfulPackages);
        QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
        const auto sessionAfter = SynthrtEngine::instance().session().snapshot();
        QVERIFY(sessionAfter);
        QCOMPARE(sessionAfter->catalogFingerprint, sessionBefore->catalogFingerprint);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBefore);
        QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
        QTRY_VERIFY(taskManager->tasks().isEmpty());
    }
}

void ApplicationWorkflowTests::packageVersionsResolveConsistentlyAcrossCatalogAndDspx() {
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto roots = context->m_appOptions->general()->packageSearchPaths;
    const auto restore = qScopeGuard([&] {
        const auto restored = packageManager->refreshInstalledPackages(roots);
        QVERIFY2(restored, qPrintable(restored ? QString{} : restored.getError().message));
    });
    const auto fixture =
        packageManager->refreshInstalledPackages({QString::fromUtf8(LITE_TEST_VOICEBANK_ROOT)});
    QVERIFY2(fixture, qPrintable(fixture ? QString{} : fixture.getError().message));
    const SingerIdentifier exact{QStringLiteral("fixture"), QStringLiteral("ci-fixture"),
                                 QVersionNumber(1, 0)};
    auto alias = exact;
    alias.packageVersion = QVersionNumber(1, 0, 0);
    const auto singer = packageManager->findSingerByIdentifier(exact);
    QVERIFY(!singer.isEmpty());
    QCOMPARE(packageManager->findSingerByIdentifier(alias), singer);
    QCOMPARE(packageManager->findPackageByIdentifier(alias).id(), exact.packageId);
    auto &engine = SynthrtEngine::instance();
    QVERIFY(engine.singerSnapshot(alias).hasValue());
    QVERIFY(!engine.packageDirectory(alias).empty());
    QCOMPARE(engine.packageDirectory(alias), engine.packageDirectory(exact));
    auto changed = exact;
    changed.packageVersion = QVersionNumber(1, 0, 1);
    QVERIFY(packageManager->findSingerByIdentifier(changed).isEmpty());
    InferInputBase input;
    input.timeline = context->m_appModel->timeline();
    input.identifier = exact;
    const auto signature = input.semanticSignature(QStringLiteral("acoustic"));
    input.identifier = alias;
    QCOMPARE(input.semanticSignature(QStringLiteral("acoustic")), signature);
    input.identifier = changed;
    QVERIFY(input.semanticSignature(QStringLiteral("acoustic")) != signature);
    auto unsupported = exact;
    unsupported.packageVersion = QVersionNumber{1, 0, 0, 0, 1};
    QVERIFY(!engine.singerSnapshot(unsupported).hasValue());
    QVERIFY(engine.packageDirectory(unsupported).empty());
    QVERIFY(!engine.inferencePackageVersion(unsupported).hasValue());
    auto zero = exact;
    zero.packageVersion = QVersionNumber(0, 0);
    QVERIFY(!engine.inferencePackageVersion(zero).hasValue());

    AppModel source;
    source.setTimeline(context->m_appModel->timeline());
    auto *track = new Track;
    QVERIFY(source.appendTrack(track));
    track->setVoiceContext(SingerInfo(alias), {}, {});
    auto *phrase = new SingingClip;
    phrase->setLength(960);
    phrase->setClipLen(960);
    phrase->setOwnVoiceContext(SingerInfo(unsupported), {}, {});
    track->insertClip(phrase);
    DspxProjectConverter converter;
    const auto path = dataRoot.filePath(QStringLiteral("versioned-singers.dspx"));
    QString error;
    QVERIFY2(converter.save(path, &source, error), qPrintable(error));
    AppModel loaded;
    QVERIFY2(converter.load(path, &loaded, error, ImportMode::NewProject), qPrintable(error));
    QVERIFY(!loaded.tracks().isEmpty());
    const auto *reopened = loaded.tracks().first();
    QCOMPARE(reopened->singerInfo(), singer);
    QVERIFY(reopened->clips().count() > 0);
    const auto *local = dynamic_cast<SingingClip *>(*reopened->clips().begin());
    QVERIFY(local);
    QCOMPARE(local->ownSingerInfo().identifier().packageVersion, unsupported.packageVersion);
    QVERIFY(local->ownSingerInfo().resolutionState() != ResolutionState::Resolved);
}

void ApplicationWorkflowTests::packageRefreshPreservesEditedPronunciationAndTiming() {
    prepareVoicebankTarget();
    if (QTest::currentTestFailed())
        return;

    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto path = files.filePath(QStringLiteral("timing.dspx"));
    const auto clipId = Automation::ClipId(clip->id());
    const auto noteId = Automation::NoteId(note->id());
    const auto language = clip->fallbackLanguage();
    QVERIFY(!language.isEmpty());
    const auto pronunciation = note->pronunciation().original;
    QVERIFY(!pronunciation.isEmpty());
    const QPointer<InferPiece> initialPiece(piece);
    Automation::NoteWordPatchDto word;
    word.noteId = noteId;
    word.language = QString{};
    word.pronunciation = Pronunciation({}, pronunciation);
    QVERIFY(runtime().notes().patchWordProperties(commandContext(), clipId, {word}));
    QTRY_VERIFY_WITH_TIMEOUT(!initialPiece && inferenceSettled(clip), 15000);

    // The user moved boundaries without overriding the generated phoneme names.
    const auto names = note->phonemeNameSeq().original;
    QVERIFY(!names.isEmpty());
    QVERIFY(!note->phonemeNameSeq().isEdited());
    QList<int> offsets;
    for (qsizetype i = 0; i < names.size(); ++i)
        offsets.append(static_cast<int>(i) * 20 - 20);
    const QPointer<InferPiece> beforeTiming(clip->pieces().first());
    QVERIFY(runtime().notes().setPhonemeOffsets(commandContext(), clipId, noteId, offsets));
    QTRY_VERIFY_WITH_TIMEOUT(!beforeTiming && inferenceSettled(clip), 15000);
    QVERIFY(runtime().documents().saveDocument(commandContext(), path));
    const auto *savedEdit = historyManager->nextUndoEntry();
    QVERIFY(savedEdit);

    const auto verifyWord = [&](const Note &actual) {
        QVERIFY(actual.language().isEmpty());
        QCOMPARE(actual.pronunciation().edited, pronunciation);
        QCOMPARE(actual.phonemeNameSeq().original, names);
        QVERIFY(!actual.phonemeNameSeq().isEdited());
        QCOMPARE(actual.phonemeOffsetSeq().edited, offsets);
    };
    const auto verifySavedWord = [&] {
        QVERIFY(historyManager->isOnSavePoint());
        QCOMPARE(historyManager->nextUndoEntry(), savedEdit);
        verifyWord(*note);
        QVERIFY(runtime().documents().saveDocument(commandContext(), path));
        AppModel loaded;
        DspxProjectConverter converter;
        QString error;
        QVERIFY2(converter.load(path, &loaded, error, ImportMode::NewProject), qPrintable(error));
        SingingClipPhonemeNormalizer::normalizeEditedOffsets(loaded);
        QVERIFY(!loaded.tracks().isEmpty());
        const auto &clips = loaded.tracks().first()->clips();
        QVERIFY(clips.count() > 0);
        const auto *reopened = dynamic_cast<SingingClip *>(*clips.begin());
        QVERIFY(reopened && reopened->notes().count() > 0);
        verifyWord(**reopened->notes().begin());
    };
    {
        QTemporaryDir unavailable;
        QVERIFY(unavailable.isValid());
        const auto roots = context->m_appOptions->general()->packageSearchPaths;
        const auto restore = qScopeGuard([&] {
            const auto restored = packageManager->refreshInstalledPackages(roots);
            QVERIFY2(restored, qPrintable(restored ? QString{} : restored.getError().message));
        });
        const auto empty = packageManager->refreshInstalledPackages({unavailable.path()});
        QVERIFY2(empty, qPrintable(empty ? QString{} : empty.getError().message));
        QTRY_COMPARE(clip->singerInfo().resolutionState(), ResolutionState::Missing);
        QVERIFY(!LanguageCompatibility::conversionSupport(clip->singerInfo()).isKnown());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QVERIFY(clip->pieces().isEmpty());
        verifySavedWord();
    }
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(clip->singerInfo().resolutionState(), ResolutionState::Resolved);
    QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(clip), 15000);
    QCOMPARE(note->resolvedLanguage(), language);
    verifySavedWord();

    // A resolved singer with no conversion routes has a diagnostic of its own.
    auto unroutable = clip->singerInfo();
    unroutable.setConversionLanguages({});
    clip->setOwnVoiceContext(unroutable, clip->speakerInfo(), clip->speakerMixData());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QVERIFY(clip->noteInferenceErrors().contains(note->id()));
    QCOMPARE(clip->noteInferenceErrors().value(note->id()).reason,
             NoteInferenceIssueReason::UnsupportedLanguage);
    verifyWord(*note);
    const auto restored = runtime().packages().resolveDocumentVoices(commandContext());
    QVERIFY(restored && restored.get().changed);
    QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(clip), 15000);
    QVERIFY(!clip->noteInferenceErrors().contains(note->id()));
    verifyWord(*note);

    const QPointer<InferPiece> beforeLanguageChange(clip->pieces().first());
    const auto otherLanguage =
        language == QStringLiteral("eng") ? QStringLiteral("cmn") : QStringLiteral("eng");
    QVERIFY(runtime().notes().setLanguages(commandContext(), clipId, {noteId}, otherLanguage));
    QVERIFY(note->pronunciation().edited.isEmpty());
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(runtime().history().undo(commandContext()));
    QVERIFY(historyManager->isOnSavePoint());
    QTRY_VERIFY_WITH_TIMEOUT(!beforeLanguageChange && inferenceSettled(clip), 15000);
    verifyWord(*note);
}

void ApplicationWorkflowTests::failedPhonemeConversionKeepsTimingWithoutReusingGeneratedNames() {
    prepareVoicebankTarget();
    if (QTest::currentTestFailed())
        return;

    // A saved phrase can have names and hand-timed boundaries from a route the
    // installed singer no longer provides. A separate phrase has manual names too.
    Automation::NoteDraftDto timed;
    timed.localStart = 2400;
    timed.length = note->length();
    timed.keyIndex = note->keyIndex();
    timed.lyric = note->lyric();
    timed.language = QStringLiteral("und");
    timed.pronunciation.edited = note->pronunciation().original;
    timed.phonemes = note->phonemes();
    const auto names = timed.phonemes.nameSeq.original;
    QVERIFY(!names.isEmpty() && !timed.phonemes.nameSeq.isEdited());
    for (qsizetype i = 0; i < names.size(); ++i)
        timed.phonemes.offsetSeq.edited.append(static_cast<int>(i) * 20 - 20);
    auto manual = timed;
    manual.localStart = 4320;
    manual.phonemes.nameSeq.edited = names;
    const auto clipId = Automation::ClipId(clip->id());
    QVERIFY(runtime().notes().insertNotes(commandContext(), clipId, {timed, manual}));
    const auto notes = clip->notes().toList();
    QCOMPARE(notes.size(), 3);
    QCOMPARE(notes.at(1)->phonemeOffsetSeq().edited, timed.phonemes.offsetSeq.edited);
    QCOMPARE(notes.at(2)->phonemeNameSeq().edited, names);
    const auto failedId = notes.at(1)->id();
    QTRY_VERIFY_WITH_TIMEOUT(!clip->noteInferenceErrors().value(failedId).detail.isEmpty(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 15000);
    const auto issue = clip->noteInferenceErrors().value(failedId);
    QCOMPARE(issue.reason, NoteInferenceIssueReason::UnsupportedLanguage);
    QVERIFY(issue.otherReasons.contains(NoteInferenceIssueReason::MissingPhonemes));
    QVERIFY(!clip->findPiecesByNotes({note}).isEmpty());
    QVERIFY(clip->findPiecesByNotes({notes.at(1)}).isEmpty());
    QVERIFY(!clip->findPiecesByNotes({notes.at(2)}).isEmpty());

    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto path = files.filePath(QStringLiteral("partially-routable.dspx"));
    QVERIFY(runtime().documents().saveDocument(commandContext(), path));
    AppModel loaded;
    DspxProjectConverter converter;
    QString error;
    QVERIFY2(converter.load(path, &loaded, error, ImportMode::NewProject), qPrintable(error));
    SingingClipPhonemeNormalizer::normalizeEditedOffsets(loaded);
    QVERIFY(!loaded.tracks().isEmpty() && loaded.tracks().first()->clips().count() > 0);
    auto *reopened = dynamic_cast<SingingClip *>(*loaded.tracks().first()->clips().begin());
    QVERIFY(reopened);
    const auto reloaded = reopened->notes().toList();
    QCOMPARE(reloaded.size(), 3);
    const auto *preserved = reloaded.at(1);
    QCOMPARE(preserved->pronunciation().edited, timed.pronunciation.edited);
    QCOMPARE(preserved->phonemeNameSeq().original, names);
    QVERIFY(!preserved->phonemeNameSeq().isEdited());
    QCOMPARE(preserved->phonemeOffsetSeq().edited, timed.phonemes.offsetSeq.edited);
    QCOMPARE(reloaded.at(2)->phonemeNameSeq().edited, names);
}

void ApplicationWorkflowTests::localizedPackageMetadataLoadsAndUpdatesWithTheVersion_data() {
    QTest::addColumn<bool>("sharedStages");
    QTest::newRow("stages-in-singer-package") << false;
    QTest::newRow("vocoder-in-dependent-package") << true;
}

void ApplicationWorkflowTests::localizedPackageMetadataLoadsAndUpdatesWithTheVersion() {
    QFETCH(bool, sharedStages);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto originalPaths = context->m_appOptions->general()->packageSearchPaths;
    const auto original = packageManager->installedPackages().successfulPackages;
    const auto originalPackage =
        std::find_if(original.cbegin(), original.cend(),
                     [](const auto &item) { return item.id() == QStringLiteral("ci-fixture"); });
    QVERIFY(originalPackage != original.cend() && !originalPackage->singers().isEmpty());
    const auto baseline = originalPackage->singers().first();
    QCOMPARE(baseline.resolutionState(), ResolutionState::Resolved);
    QVERIFY(baseline.capability() && baseline.capability()->acousticParameters);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("ci-fixture@1.0.0"));
    std::error_code error;
    std::filesystem::copy(std::filesystem::u8path(LITE_TEST_VOICEBANK_ROOT),
                          std::filesystem::u8path(root.toUtf8().constData()),
                          std::filesystem::copy_options::recursive, error);
    QVERIFY2(!error, qPrintable(QString::fromStdString(error.message())));
    const auto restore = qScopeGuard([&] {
        const auto result = packageManager->refreshInstalledPackages(originalPaths);
        QVERIFY2(result, qPrintable(result ? QString{} : result.getError().message));
        QCOMPARE(packageManager->installedPackages().successfulPackages, original);
    });
    const auto rewrite = [&](const QString &packageRoot, const QString &relativePath, auto amend) {
        QFile file(QDir(packageRoot).filePath(relativePath));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto document = QJsonDocument::fromJson(file.readAll());
        QVERIFY(document.isObject());
        auto object = document.object();
        amend(object);
        file.close();
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const auto bytes = QJsonDocument(object).toJson();
        QCOMPARE(file.write(bytes), qint64(bytes.size()));
    };
    const auto localized = [](const QString &fallback, const QString &chinese) {
        return QJsonObject{
            {QStringLiteral("_"),     fallback},
            {QStringLiteral("zh-CN"), chinese }
        };
    };
    QStringList searchPaths{root};
    if (sharedStages) {
        const auto stageRoot = directory.filePath(QStringLiteral("ci-fixture-stages@1.0.0"));
        std::filesystem::copy(std::filesystem::u8path(LITE_TEST_VOICEBANK_ROOT),
                              std::filesystem::u8path(stageRoot.toUtf8().constData()),
                              std::filesystem::copy_options::recursive, error);
        QVERIFY2(!error, qPrintable(QString::fromStdString(error.message())));
        rewrite(stageRoot, QStringLiteral("desc.json"), [](QJsonObject &object) {
            object.insert(QStringLiteral("id"), QStringLiteral("ci-fixture-stages"));
            auto contributes = object.value(QStringLiteral("contributes")).toObject();
            contributes.insert(QStringLiteral("singers"), QJsonArray{});
            contributes.insert(QStringLiteral("inferences"),
                               QJsonArray{QStringLiteral("inferences/vocoder/config.json")});
            object.insert(QStringLiteral("contributes"), contributes);
        });
        rewrite(root, QStringLiteral("desc.json"), [](QJsonObject &object) {
            object.insert(QStringLiteral("dependencies"),
                          QJsonArray{QStringLiteral("ci-fixture-stages")});
            auto contributes = object.value(QStringLiteral("contributes")).toObject();
            QJsonArray inferences;
            for (const auto &inference : contributes.value(QStringLiteral("inferences")).toArray()) {
                if (inference.toString() != QStringLiteral("inferences/vocoder/config.json"))
                    inferences.append(inference);
            }
            contributes.insert(QStringLiteral("inferences"), inferences);
            object.insert(QStringLiteral("contributes"), contributes);
        });
        if (QTest::currentTestFailed())
            return;
        searchPaths.append(stageRoot);
    }
    rewrite(root, QStringLiteral("desc.json"), [&](QJsonObject &object) {
        object.insert(QStringLiteral("vendor"),
                      localized(QStringLiteral("Fixture vendor"), QStringLiteral("测试制作方")));
        object.insert(QStringLiteral("description"),
                      localized(QStringLiteral("Catalog fixture"), QStringLiteral("目录测试资源")));
    });
    if (QTest::currentTestFailed())
        return;
    rewrite(root, QStringLiteral("characters/fixture/config.json"), [&](QJsonObject &object) {
        object.insert(QStringLiteral("name"),
                      localized(QStringLiteral("Fixture singer"), QStringLiteral("测试歌手")));
        auto configuration = object.value(QStringLiteral("configuration")).toObject();
        auto speakers = configuration.value(QStringLiteral("speakers")).toArray();
        QVERIFY(!speakers.isEmpty());
        auto speaker = speakers.first().toObject();
        speaker.insert(QStringLiteral("name"),
                       localized(QStringLiteral("Clear"), QStringLiteral("清亮声线")));
        speakers[0] = speaker;
        configuration.insert(QStringLiteral("speakers"), speakers);
        auto languages = configuration.value(QStringLiteral("languages")).toArray();
        QVERIFY(!languages.isEmpty());
        auto language = languages.first().toObject();
        language.insert(QStringLiteral("name"),
                        localized(QStringLiteral("Mandarin"), QStringLiteral("普通话")));
        languages[0] = language;
        configuration.insert(QStringLiteral("languages"), languages);
        object.insert(QStringLiteral("configuration"), configuration);
    });
    if (QTest::currentTestFailed())
        return;
    const auto before = runtime().documentVersion();
    const auto project = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    const QList<QPair<QString, QString>> releases{
        {QStringLiteral("1.0.0"), QStringLiteral("测试制作方")    },
        {QStringLiteral("1.0.1"), QStringLiteral("更新后的制作方")},
    };
    for (const auto &[version, vendor] : releases) {
        rewrite(root, QStringLiteral("desc.json"), [&](QJsonObject &object) {
            object.insert(QStringLiteral("version"), version);
            object.insert(QStringLiteral("vendor"),
                          localized(QStringLiteral("Fixture vendor"), vendor));
        });
        if (QTest::currentTestFailed())
            return;
        const auto result = packageManager->refreshInstalledPackages(searchPaths);
        QVERIFY2(result, qPrintable(result ? QString{} : result.getError().message));
        const auto &packages = result.get().successfulPackages;
        const auto package = std::find_if(packages.cbegin(), packages.cend(), [](const auto &item) {
            return item.id() == QStringLiteral("ci-fixture");
        });
        QVERIFY(package != packages.cend());
        QCOMPARE(package->version().normalized(), QVersionNumber::fromString(version).normalized());
        QCOMPARE(package->displayVendor(QStringLiteral("zh-CN")), vendor);
        QCOMPARE(package->displayDescription(QStringLiteral("zh-CN")),
                 QStringLiteral("目录测试资源"));
        QVERIFY(!package->singers().isEmpty());
        const auto singer = package->singers().first();
        QCOMPARE(singer.resolutionState(), ResolutionState::Resolved);
        QVERIFY(singer.capability());
        if (sharedStages) {
            QCOMPARE(singer.capability()->vocoderPitchControllable,
                     baseline.capability()->vocoderPitchControllable);
            const auto stages =
                std::find_if(packages.cbegin(), packages.cend(), [](const auto &item) {
                    return item.id() == QStringLiteral("ci-fixture-stages");
                });
            QVERIFY(stages != packages.cend());
            QVERIFY(stages->singers().isEmpty());
        } else {
            QCOMPARE(singer.capability(), baseline.capability());
        }
        QCOMPARE(singer.displayName(QStringLiteral("zh-CN")), QStringLiteral("测试歌手"));
        QCOMPARE(singer.displayName(QStringLiteral("de")), QStringLiteral("Fixture singer"));
        QVERIFY(!singer.speakers().isEmpty() && !singer.languages().isEmpty());
        QCOMPARE(singer.speakers().first().displayName(QStringLiteral("zh-CN")),
                 QStringLiteral("清亮声线"));
        QCOMPARE(singer.languages().first().displayName(QStringLiteral("zh-CN")),
                 QStringLiteral("普通话"));
        QCOMPARE(packageManager->findSingerByIdentifier(singer.identifier()), singer);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), project);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
    }
}
