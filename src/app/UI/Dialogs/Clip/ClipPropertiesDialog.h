#pragma once

#include "UI/Dialogs/Base/OKCancelDialog.h"

class ClipPropertiesDialog final : public OKCancelDialog {
    Q_OBJECT
    Q_PROPERTY(QString gainText READ gainText NOTIFY gainChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)

public:
    ClipPropertiesDialog(const QString &clipName, double gain, bool muted,
                         WindowDialogs::Owner parent = {});

    [[nodiscard]] double gain() const {
        return m_gain;
    }

    [[nodiscard]] bool muted() const {
        return m_muted;
    }

    [[nodiscard]] QString gainText() const;
    void setMuted(bool muted);

    Q_INVOKABLE bool setGainFromText(const QString &text);
    Q_INVOKABLE void stepGain(int steps);
    Q_INVOKABLE void resetGain();
    void accept() override;

signals:
    void gainChanged();
    void mutedChanged();

private:
    double m_gain = 0.0;
    bool m_muted = false;
    bool m_gainInputValid = true;
};
