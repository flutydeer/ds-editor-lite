#pragma once

#include "../OptionPageModel.h"

class QQuickItem;
class SettingPageSynthHelper;
class MidiInputNoteMonitor;

class MidiPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit MidiPage(AppOptionsDialog *host);
    ~MidiPage() override;
    QVariantMap values() const override;
    QVariantMap choices() const override;
    bool commit(const QString &key, const QVariant &value) override;
    bool finish() override;
    Q_INVOKABLE void preview(const QString &key, double value);
    Q_INVOKABLE void resetSynthesizer();
    Q_INVOKABLE void attachKeyboard(QQuickItem *slot);

signals:
    void noteStarted(int key);
    void noteReleased(int key);
    void allNotesReleased();

private:
    void syncPreview();
    SettingPageSynthHelper *m_preview;
    MidiInputNoteMonitor *m_monitor;
    bool m_dirty = false;
};
