#include "ClipPropertiesDialog.h"

#include <lite/GUI/Utils/VolumeUtils.h>

ClipPropertiesDialog::ClipPropertiesDialog(const QString &clipName, const double gain,
                                           const bool muted, WindowDialogs::Owner parent)
    : OKCancelDialog(parent), m_gain(gain), m_muted(muted) {
    setObjectName(QStringLiteral("clipPropertiesDialog"));
    setTitle(tr("Clip Properties"));
    setHeading(tr("Clip Properties"));
    setDescription(clipName);
    setFormSource(QUrl(QStringLiteral("qrc:/ui/ClipPropertiesForm.qml")),
                  {{QStringLiteral("dialog"), QVariant::fromValue(this)}});
    fitToForm();
}

QString ClipPropertiesDialog::gainText() const {
    return VolumeUtils::gainText(m_gain);
}

void ClipPropertiesDialog::setMuted(const bool muted) {
    if (m_muted == muted)
        return;
    m_muted = muted;
    emit mutedChanged();
}

bool ClipPropertiesDialog::setGainFromText(const QString &text) {
    double parsed = 0.0;
    if (!VolumeUtils::tryParseGainText(text, parsed)) {
        m_gainInputValid = false;
        return false;
    }
    m_gainInputValid = true;
    const auto next = parsed == m_gain ? parsed : VolumeUtils::clampGain(parsed);
    m_gain = next;
    // Refresh a reverted or reformatted edit even when the value did not move.
    emit gainChanged();
    return true;
}

void ClipPropertiesDialog::stepGain(const int steps) {
    const auto next = VolumeUtils::clampGain(m_gain + steps);
    if (m_gain == next)
        return;
    m_gain = next;
    emit gainChanged();
}

void ClipPropertiesDialog::resetGain() {
    m_gainInputValid = true;
    if (m_gain == 0.0)
        return;
    m_gain = 0.0;
    emit gainChanged();
}

void ClipPropertiesDialog::accept() {
    if (!m_gainInputValid)
        return;
    OKCancelDialog::accept();
}
