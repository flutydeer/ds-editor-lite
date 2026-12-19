#pragma once

#include <lite/Core/SingletonRegistry.h>
#include "UI/Utils/QuickMenuActions.h"
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <QColor>
#include <QPointer>
#include <functional>

class SingerMenuActions;
class QQuickItem;
class QWindow;

class TrackControlView final : public QObject, public ITrack {
    Q_OBJECT
    Q_PROPERTY(QString name READ name NOTIFY presentationChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY presentationChanged)
    Q_PROPERTY(bool solo READ solo NOTIFY presentationChanged)
    Q_PROPERTY(int paletteIndex READ colorIndex NOTIFY presentationChanged)
    Q_PROPERTY(QColor indexColor READ indexColor NOTIFY presentationChanged)
    Q_PROPERTY(QColor indexTextColor READ indexTextColor NOTIFY presentationChanged)
    Q_PROPERTY(QString singerLabel READ singerLabel NOTIFY singerChanged)
    Q_PROPERTY(bool singerAvailable READ singerAvailable NOTIFY singerChanged)
    Q_PROPERTY(LevelMeterViewModel *levels READ levels NOTIFY levelsChanged)
public:
    explicit TrackControlView(Track *track, QQuickItem *owner, QObject *parent);
    [[nodiscard]] Track *track() const;
    [[nodiscard]] QString name() const override;
    void setName(const QString &name) override;
    [[nodiscard]] TrackControl control() const override;
    void setControl(const TrackControl &control) override;
    [[nodiscard]] int colorIndex() const override;
    void setColorIndex(int index) override;
    [[nodiscard]] bool muted() const;
    [[nodiscard]] bool solo() const;
    [[nodiscard]] QColor indexColor() const;
    [[nodiscard]] QColor indexTextColor() const;
    [[nodiscard]] QString singerLabel() const;
    [[nodiscard]] bool singerAvailable() const;
    [[nodiscard]] LevelMeterViewModel *levels() const;
    void setLevels(LevelMeterViewModel *model);
    SingerMenuActions *singerActions();
    Q_INVOKABLE QList<QuickMenuEntry> singerMenu();
    void updateTrackColor();
    void refreshSingerComboPresentation();

    Q_INVOKABLE void rename(const QString &name);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void toggleSolo();
    Q_INVOKABLE void resetClipIndicator();
    Q_INVOKABLE void previewColor(int index);
    Q_INVOKABLE void cancelColorPreview();
    Q_INVOKABLE void chooseColor(int index);
    Q_INVOKABLE void insertAfter();
    Q_INVOKABLE void remove();

signals:
    void presentationChanged();
    void singerChanged();
    void levelsChanged();
    void singerMenuInvalidated();
    void insertNewTrackTriggered();
    void removeTrackTriggered(int id);

private:
    void updateControl(const TrackControl &control);
    void selectSinger();
    void onPresetApplied(const SingerInfo &singer, const SpeakerMixModel::SpeakerMixData &mix);
    void onManagePresetsAction(const SingerInfo &singer);
    void confirmVoiceLanguageChange(const SingerInfo &singer, std::function<void()> apply);
    void closeWithTrackView(QObject &dialog) const;
    [[nodiscard]] QWindow *presentationWindow() const;

    QPointer<Track> m_track;
    QPointer<QQuickItem> m_owner;
    SingletonRegistry::Context m_context;
    SingerMenuActions *m_singers = nullptr;
    QPointer<LevelMeterViewModel> m_levels;
    QString m_name;
    TrackControl m_control;
    int m_colorBeforePreview = -1;
};
