#pragma once

#include "../OptionPageModel.h"
#include <optional>

class AudioPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit AudioPage(AppOptionsDialog *host);
    ~AudioPage() override;
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
    Q_INVOKABLE void preview(Setting::Key key, double value);
    Q_INVOKABLE void trigger(Setting::Key key);

private:
    void refreshDevices();
    QMetaObject::Connection m_deviceChanges;
    OptionChoiceList m_drivers;
    QStringList m_devices;
    bool m_hasDefault = false;
    QList<qint64> m_buffers;
    QList<double> m_rates;
    std::optional<int> m_hotPlug;
    std::optional<qint64> m_readAhead;
    std::optional<float> m_previewGain;
    std::optional<float> m_previewPan;
};
