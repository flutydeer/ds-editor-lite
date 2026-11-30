#include "tst_voice_and_inference.h"

#include <QtTest/QTest>
#include "Modules/Inference/SingerSessionCache.h"

#include <chrono>
#include <memory>

namespace {

    struct FakeHandle {
        explicit FakeHandle(int &destroyedCount) : destroyedCount(destroyedCount) {
        }

        ~FakeHandle() {
            ++destroyedCount;
        }

        bool isStale() const noexcept {
            return stale;
        }

        int &destroyedCount;
        bool stale = false;
    };

    struct FakeClock {
        using duration = std::chrono::milliseconds;
        using rep = duration::rep;
        using period = duration::period;
        using time_point = std::chrono::time_point<FakeClock>;
        static constexpr bool is_steady = true;

        static time_point now() noexcept {
            return current;
        }

        static void reset() noexcept {
            current = time_point{};
        }

        static void advance(const duration amount) noexcept {
            current += amount;
        }

        inline static time_point current{};
    };

    using FakeCache = SingerSessionCache<FakeHandle, FakeClock>;

    SingerIdentifier makeIdentifier(const QString &singerId) {
        SingerIdentifier identifier;
        identifier.packageId = QStringLiteral("package");
        identifier.singerId = singerId;
        identifier.packageVersion = QVersionNumber(1, 0, 0);
        return identifier;
    }

}

void VoiceAndInferenceTests::singerSessionCacheRefreshPreservesSelection() {
    FakeCache cache;
    int destroyed = 0;
    const auto id = makeIdentifier(QStringLiteral("singer"));
    cache.retainOnly({id});
    auto lease = cache.acquire(id, [&] { return std::make_shared<FakeHandle>(destroyed); });
    lease.reset();
    QCOMPARE(destroyed, 0);
    auto retired = cache.clear(false);
    retired.clear();
    QCOMPARE(destroyed, 1);
    QCOMPARE(cache.retainedIdentifiers(), QSet<SingerIdentifier>{id});
    auto fresh = cache.acquire(id, [&] { return std::make_shared<FakeHandle>(destroyed); });
    fresh.reset();
    QCOMPARE(destroyed, 1);
    cache.clear();
    QCOMPARE(destroyed, 2);
}

void VoiceAndInferenceTests::singerSessionCacheRejectsInvalidatedFactoryResults_data() {
    QTest::addColumn<bool>("clearDuringFactory");
    QTest::addColumn<bool>("createReplacement");
    QTest::newRow("clear-during-factory") << true << false;
    QTest::newRow("clear-with-new-entry") << true << true;
    QTest::newRow("stale-factory-result") << false << false;
}

void VoiceAndInferenceTests::singerSessionCacheRejectsInvalidatedFactoryResults() {
    QFETCH(bool, clearDuringFactory);
    QFETCH(bool, createReplacement);
    int destroyed = 0;
    FakeCache cache;
    const auto id = makeIdentifier(QStringLiteral("singer"));
    cache.retainOnly({id});
    std::weak_ptr<FakeHandle> pending;
    std::weak_ptr<FakeHandle> replacement;
    auto lease = cache.acquire(id, [&] {
        auto result = std::make_shared<FakeHandle>(destroyed);
        pending = result;
        // The factory executes between the two locked sections. This reproduces the reload
        // interleaving deterministically, without waiting on thread timing.
        if (clearDuringFactory)
            cache.clear(false);
        else
            result->stale = true;
        if (createReplacement)
            replacement = cache.acquire(id, [&] { return std::make_shared<FakeHandle>(destroyed); });
        return result;
    });
    QCOMPARE(lease, pending.lock());
    QCOMPARE(cache.retainedIdentifiers(), QSet<SingerIdentifier>{id});
    lease.reset();
    QVERIFY(pending.expired());
    QCOMPARE(destroyed, 1);
    if (createReplacement) {
        QVERIFY(!replacement.expired());
        const auto reused = cache.acquire(id, [&] {
            QTest::qFail("The new-generation lease must remain cached", __FILE__, __LINE__);
            return std::shared_ptr<FakeHandle>{};
        });
        QCOMPARE(reused, replacement.lock());
    }
    cache.clear();
    QVERIFY(replacement.expired());
    QCOMPARE(destroyed, createReplacement ? 2 : 1);
}

void VoiceAndInferenceTests::singerSessionCacheRetainsOnlySelectedSingers() {
    FakeClock::reset();
    int creationCount = 0;
    int destroyedCount = 0;
    FakeCache cache;
    const auto firstIdentifier = makeIdentifier(QStringLiteral("first"));
    const auto secondIdentifier = makeIdentifier(QStringLiteral("second"));
    cache.retainOnly({firstIdentifier, secondIdentifier});

    const auto createHandle = [&] {
        ++creationCount;
        return std::make_shared<FakeHandle>(destroyedCount);
    };

    std::weak_ptr<FakeHandle> firstWeak;
    {
        const auto first = cache.acquire(firstIdentifier, createHandle);
        firstWeak = first;
    }
    QVERIFY2(!firstWeak.expired(), "cache retains the handle after the caller releases it");

    auto reused = cache.acquire(firstIdentifier, createHandle);
    QCOMPARE(reused, firstWeak.lock());
    QCOMPARE(creationCount, 1);
    reused.reset();

    auto second = cache.acquire(secondIdentifier, createHandle);
    const auto secondWeak = std::weak_ptr<FakeHandle>(second);
    second.reset();

    auto releaseResult = cache.retainOnly({secondIdentifier});
    QCOMPARE(releaseResult.released, 1);
    QCOMPARE(releaseResult.handles.size(), 1);
    QVERIFY2(!firstWeak.expired(), "transferred handle remains alive for deferred release");
    releaseResult.handles.clear();
    QVERIFY2(firstWeak.expired(), "a deselected singer handle is released");
    QVERIFY2(!secondWeak.expired(), "a selected singer handle remains cached");

    auto uncached = cache.acquire(firstIdentifier, createHandle);
    const auto uncachedWeak = std::weak_ptr<FakeHandle>(uncached);
    uncached.reset();
    QVERIFY2(uncachedWeak.expired(), "a deselected singer cannot re-enter the cache");

    cache.clear();
    QVERIFY2(secondWeak.expired(), "clearing releases the remaining cached handle");
    QCOMPARE(creationCount, 3);
    QCOMPARE(destroyedCount, 3);
}

void VoiceAndInferenceTests::singerSessionCacheLatestRetainedIdentifiers() {
    FakeCache cache;
    const auto firstIdentifier = makeIdentifier(QStringLiteral("first"));
    const auto secondIdentifier = makeIdentifier(QStringLiteral("second"));

    cache.retainOnly({firstIdentifier});
    cache.retainOnly({secondIdentifier});
    cache.retainOnly({firstIdentifier});

    QCOMPARE(cache.retainedIdentifiers(), QSet{firstIdentifier});
}

void VoiceAndInferenceTests::singerSessionCacheActiveCallerAndStaleReplacement() {
    FakeClock::reset();
    int creationCount = 0;
    int destroyedCount = 0;
    FakeCache cache;
    const auto identifier = makeIdentifier(QStringLiteral("singer"));
    cache.retainOnly({identifier});

    const auto createHandle = [&] {
        ++creationCount;
        return std::make_shared<FakeHandle>(destroyedCount);
    };

    auto active = cache.acquire(identifier, createHandle);
    active->stale = true;
    const auto staleWeak = std::weak_ptr<FakeHandle>(active);
    auto replacement = cache.acquire(identifier, createHandle);
    QVERIFY2(replacement != active, "a stale handle is replaced");
    QCOMPARE(creationCount, 2);
    active.reset();
    QVERIFY2(staleWeak.expired(), "the displaced stale handle is released");

    const auto replacementWeak = std::weak_ptr<FakeHandle>(replacement);
    auto releaseResult = cache.retainOnly({});
    QCOMPARE(releaseResult.released, 1);
    QCOMPARE(releaseResult.handles.size(), 1);
    releaseResult.handles.clear();
    QVERIFY2(!replacementWeak.expired(), "an active caller survives cache eviction");
    replacement.reset();
    QVERIFY2(replacementWeak.expired(), "an evicted handle releases after its caller exits");
    QCOMPARE(destroyedCount, 2);
}

void VoiceAndInferenceTests::singerSessionCacheLeastRecentlyUsedEviction() {
    FakeClock::reset();
    int creationCount = 0;
    int destroyedCount = 0;
    FakeCache cache;
    const auto firstIdentifier = makeIdentifier(QStringLiteral("first"));
    const auto secondIdentifier = makeIdentifier(QStringLiteral("second"));
    const auto thirdIdentifier = makeIdentifier(QStringLiteral("third"));
    cache.retainOnly({firstIdentifier, secondIdentifier, thirdIdentifier});

    const auto createHandle = [&] {
        ++creationCount;
        return std::make_shared<FakeHandle>(destroyedCount);
    };

    auto first = cache.acquire(firstIdentifier, createHandle);
    const auto firstWeak = std::weak_ptr<FakeHandle>(first);
    first.reset();
    FakeClock::advance(std::chrono::milliseconds(10));
    auto second = cache.acquire(secondIdentifier, createHandle);
    const auto secondWeak = std::weak_ptr<FakeHandle>(second);
    second.reset();
    FakeClock::advance(std::chrono::milliseconds(10));
    auto third = cache.acquire(thirdIdentifier, createHandle);
    const auto thirdWeak = std::weak_ptr<FakeHandle>(third);
    third.reset();
    FakeClock::advance(std::chrono::milliseconds(10));
    auto touched = cache.acquire(firstIdentifier, createHandle);
    touched.reset();

    auto result = cache.evict(0, std::chrono::milliseconds::zero());
    QCOMPARE(result.capacity, 0);
    QVERIFY2(!firstWeak.expired(), "unlimited capacity preserves all resident handles");
    QVERIFY2(!secondWeak.expired(), "unlimited capacity preserves all resident handles");
    QVERIFY2(!thirdWeak.expired(), "unlimited capacity preserves all resident handles");

    result = cache.evict(2, std::chrono::milliseconds::zero());
    QCOMPARE(result.capacity, 1);
    QCOMPARE(result.idle, 0);
    QCOMPARE(result.handles.size(), 1);
    QVERIFY2(!secondWeak.expired(), "transferred LRU handle remains alive until released");
    result.handles.clear();
    QVERIFY2(!firstWeak.expired(), "recently reused handle remains cached");
    QVERIFY2(secondWeak.expired(), "least recently used handle is released");
    QVERIFY2(!thirdWeak.expired(), "newer handle remains cached");
    QCOMPARE(creationCount, 3);

    cache.clear();
    QVERIFY2(firstWeak.expired(), "clearing releases the remaining LRU entries");
    QVERIFY2(thirdWeak.expired(), "clearing releases the remaining LRU entries");
    QCOMPARE(destroyedCount, 3);
}

void VoiceAndInferenceTests::singerSessionCacheIdleEvictionAndActiveReuse() {
    FakeClock::reset();
    int creationCount = 0;
    int destroyedCount = 0;
    FakeCache cache;
    const auto identifier = makeIdentifier(QStringLiteral("singer"));
    cache.retainOnly({identifier});

    const auto createHandle = [&] {
        ++creationCount;
        return std::make_shared<FakeHandle>(destroyedCount);
    };

    auto handle = cache.acquire(identifier, createHandle);
    const auto weak = std::weak_ptr<FakeHandle>(handle);
    handle.reset();
    FakeClock::advance(std::chrono::milliseconds(59));
    auto result = cache.evict(8, std::chrono::milliseconds(60));
    QCOMPARE(result.idle, 0);
    QVERIFY2(!weak.expired(), "handle remains resident before the idle timeout");

    FakeClock::advance(std::chrono::milliseconds(1));
    result = cache.evict(8, std::chrono::milliseconds(60));
    QCOMPARE(result.idle, 1);
    QCOMPARE(result.handles.size(), 1);
    QVERIFY2(!weak.expired(), "idle scan transfers the expired handle for deferred release");
    result.handles.clear();
    QCOMPARE(result.idle, 1);
    QVERIFY2(weak.expired(), "idle handle is released at the timeout");

    auto active = cache.acquire(identifier, createHandle);
    const auto activeWeak = std::weak_ptr<FakeHandle>(active);
    FakeClock::advance(std::chrono::milliseconds(60));
    result = cache.evict(8, std::chrono::milliseconds(60));
    QCOMPARE(result.handles.size(), 1);
    result.handles.clear();
    QCOMPARE(result.idle, 1);
    QVERIFY2(!activeWeak.expired(), "an active caller survives idle eviction");
    auto reused = cache.acquire(identifier, createHandle);
    QCOMPARE(reused, active);
    QCOMPARE(creationCount, 2);

    active.reset();
    reused.reset();
    cache.clear();
    QVERIFY2(activeWeak.expired(), "promoted handle releases when the cache is cleared");
    QCOMPARE(destroyedCount, 2);
}

void VoiceAndInferenceTests::singerSessionCacheRejectsStaleRetentionSnapshot() {
    FakeClock::reset();
    FakeCache cache;
    const auto first = makeIdentifier(QStringLiteral("first"));
    const auto second = makeIdentifier(QStringLiteral("second"));
    int destroyedCount = 0;
    const auto createHandle = [&] {
        return std::make_shared<FakeHandle>(destroyedCount);
    };
    auto generation = std::make_shared<quint64>(1);

    const auto applied = cache.retainOnly({first}, [generation, snapshot = *generation] {
        return *generation == snapshot;
    });
    QVERIFY(applied.applied);
    auto handle = cache.acquire(first, createHandle);
    QVERIFY(handle);

    // The GUI publishes a newer selection while this maintenance pass is
    // blocked behind a factory. Its snapshot is now stale and must not mutate
    // the cache at all.
    *generation = 2;
    const auto stale = cache.retainOnly({second}, [generation, snapshot = quint64{1}] {
        return *generation == snapshot;
    });
    QVERIFY2(!stale.applied, "a superseded snapshot must be rejected at the admission point");
    QVERIFY(stale.handles.empty());
    QCOMPARE(stale.released, 0);
    QVERIFY(cache.retainedIdentifiers().contains(first));
    QVERIFY(!cache.retainedIdentifiers().contains(second));
    QCOMPARE(cache.acquire(first, createHandle), handle);
    QCOMPARE(destroyedCount, 0);

    // A current snapshot still applies normally.
    const auto current = cache.retainOnly({second}, [generation, snapshot = *generation] {
        return *generation == snapshot;
    });
    QVERIFY(current.applied);
    QCOMPARE(current.released, 1);
    QCOMPARE(current.handles.size(), 1);
    QVERIFY(cache.retainedIdentifiers().contains(second));
    QVERIFY(!cache.retainedIdentifiers().contains(first));

    // No admission predicate keeps the original, unguarded behavior.
    cache.retainOnly({first});
    QVERIFY(cache.retainedIdentifiers().contains(first));
    QVERIFY(!cache.retainedIdentifiers().contains(second));
}
