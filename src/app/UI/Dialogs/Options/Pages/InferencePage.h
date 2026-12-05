#pragma once

#include "../OptionPageModel.h"
#include "Modules/Inference/Utils/InferCacheUtils.h"
#include "Modules/Inference/Models/GpuInfo.h"
#include <QFutureWatcher>
#include <functional>

class InferencePage final : public OptionPageModel {
    Q_OBJECT
public:
    using GpuDetector = std::function<QList<GpuInfo>(const QString &)>;
    explicit InferencePage(AppOptionsDialog *host, GpuDetector detector = {});
    QVariantMap values() const override;
    QVariantMap choices() const override;
    bool commit(const QString &key, const QVariant &value) override;
    Q_INVOKABLE void trigger(const QString &key);

private:
    enum class ScanState { Ready, Scanning, Cleaning };
    void requestGpuDetection();
    void startGpuDetection(const QString &provider);
    void applyGpuList(QList<GpuInfo> devices);
    bool save(const QString &key, const QVariant &value, bool prompt);
    void startCacheScan();
    void confirmCleanCache();
    QString cacheDescription() const;
    GpuDetector m_gpuDetector;
    QFutureWatcher<QList<GpuInfo>> m_gpuWatcher;
    QString m_requestedProvider;
    QString m_activeProvider;
    QList<GpuInfo> m_devices;
    bool m_detecting = false;
    QFutureWatcher<InferCacheUtils::CacheStats> m_scanWatcher;
    InferCacheUtils::CacheStats m_cache;
    ScanState m_scanState = ScanState::Ready;
};
