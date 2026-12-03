#pragma once

#include <lite/Core/SingletonRegistry.h>
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/ProjectModel/Interface/ITrack.h>

#include <QColor>
#include <QObject>
#include <QPointer>

class Track;

class ChannelView final : public QObject, public ITrack {
    Q_OBJECT
    Q_PROPERTY(bool master READ isMasterChannel CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(double gain READ gain NOTIFY controlChanged)
    Q_PROPERTY(double pan READ pan NOTIFY controlChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY controlChanged)
    Q_PROPERTY(bool solo READ solo NOTIFY controlChanged)
    Q_PROPERTY(QColor activeColor READ activeColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor indexColor READ indexColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor indexTextColor READ indexTextColor NOTIFY colorsChanged)
    Q_PROPERTY(LevelMeterViewModel *levels READ levels NOTIFY levelsChanged)
public:
    explicit ChannelView(Track *track, QObject *parent);

    bool isMasterChannel() const {
        return m_master;
    }

    Track &context() const;

    QString name() const override {
        return m_name;
    }

    TrackControl control() const override {
        return m_control;
    }

    int colorIndex() const override;
    void setColorIndex(int index) override;
    void setName(const QString &name) override;
    void setControl(const TrackControl &control) override;
    void setLevels(LevelMeterViewModel *levels);

    LevelMeterViewModel *levels() const {
        return m_levels;
    }

    double gain() const {
        return m_control.gain();
    }

    double pan() const {
        return m_control.pan();
    }

    bool muted() const {
        return m_control.mute();
    }

    bool solo() const {
        return m_control.solo();
    }

    QColor activeColor() const;
    QColor indexColor() const;
    QColor indexTextColor() const;

    Q_INVOKABLE void previewGain(double gain);
    Q_INVOKABLE void previewPan(double pan);
    Q_INVOKABLE void commitGain(double gain);
    Q_INVOKABLE void commitPan(double pan);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void toggleSolo();
    Q_INVOKABLE void resetClip();
    Q_INVOKABLE QString gainText(double gain) const;
    Q_INVOKABLE QString panText(double pan) const;
    void submitValue(bool pan, const QString &text);

signals:
    void nameChanged();
    void controlChanged();
    void colorsChanged();
    void levelsChanged();

private:
    void synchronize();
    void submit(const TrackControl &control);
    static QString gainValueToString(double gain);
    static QString panValueToString(double pan);
    static bool tryParseGainValue(const QString &text, double &gain);
    static bool tryParsePanValue(const QString &text, double &pan);

    SingletonRegistry::Context m_context;
    QPointer<Track> m_track;
    QPointer<LevelMeterViewModel> m_levels;
    bool m_master;
    QString m_name;
    TrackControl m_control;
};
