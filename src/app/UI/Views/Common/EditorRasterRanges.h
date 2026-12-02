#ifndef EDITORRASTERRANGES_H
#define EDITORRASTERRANGES_H

#include <QScopeGuard>
#include <QSemaphore>
#include <QThreadPool>
#include <algorithm>
#include <memory>

// Each range owns its output. Work that cannot immediately get a pool thread
// stays on the caller, including when the caller itself runs on the pool.
template <class Draw>
void paintEditorRasterRanges(int extent, int requestedParts, const Draw &draw) {
    if (extent <= 0)
        return;
    if (requestedParts < 2 || extent == 1) {
        draw(0, extent);
        return;
    }
    auto *pool = QThreadPool::globalInstance();
    const auto parts = std::min({extent, requestedParts, pool->maxThreadCount()});
    if (parts < 2) {
        draw(0, extent);
        return;
    }
    const auto done = std::make_shared<QSemaphore>();
    int start = 0, workers = 0;
    const auto wait = qScopeGuard([&] { done->acquire(workers); });
    for (int i = 1; i < parts; ++i) {
        const auto end = int(qint64(i) * extent / parts);
        if (!pool->tryStart([&, start, end, done] {
                const auto signal = qScopeGuard([&] { done->release(); });
                draw(start, end);
            }))
            break;
        ++workers;
        start = end;
    }
    draw(start, extent);
}

#endif // EDITORRASTERRANGES_H
