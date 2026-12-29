#pragma once

#include "../OptionPageModel.h"
#include "Modules/Inference/Utils/InferCacheUtils.h"
#include <QFutureWatcher>
#include <QSet>

class FileDataPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit FileDataPage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
    Q_INVOKABLE void trigger(Setting::Key key);
    void browse(Setting::Key key) override;
    QStringList droppedPaths(Setting::Key key, const QList<QUrl> &urls) const override;

private:
    enum class ScanState { Ready, Scanning, Cleaning };
    bool applyGeneral(Setting::Key key, const QVariant &value,
                      const QSet<QString> &confirmedIds = {});
    QString cacheDescription() const;
    void startCacheScan();
    void confirmCleanCache();
    QFutureWatcher<InferCacheUtils::CacheStats> m_scanWatcher;
    InferCacheUtils::CacheStats m_cache;
    ScanState m_scanState = ScanState::Ready;
};
