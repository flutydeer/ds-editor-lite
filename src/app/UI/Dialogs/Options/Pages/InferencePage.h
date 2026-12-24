#pragma once

#include "../OptionPageModel.h"
#include "Modules/Inference/Models/GpuInfo.h"
#include <QFutureWatcher>
#include <functional>

class InferencePage final : public OptionPageModel {
    Q_OBJECT
public:
    using GpuDetector = std::function<QList<GpuInfo>(const QString &)>;
    explicit InferencePage(AppOptionsDialog *host, GpuDetector detector = {});
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;

private:
    void requestGpuDetection();
    void startGpuDetection(const QString &provider);
    void applyGpuList(QList<GpuInfo> devices);
    bool save(Setting::Key key, const QVariant &value, bool prompt);
    GpuDetector m_gpuDetector;
    QFutureWatcher<QList<GpuInfo>> m_gpuWatcher;
    QString m_requestedProvider;
    QString m_activeProvider;
    QList<GpuInfo> m_devices;
    bool m_detecting = false;
};
