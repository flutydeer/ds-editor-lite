#ifndef PLAYBACKVIEW_H
#define PLAYBACKVIEW_H

#include <QPointer>
#include <QObject>

#include "Global/PlaybackGlobal.h"
#include "Model/AppOptions/Options/AppearanceOption.h"
#include "TitleBarSections.h"

class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)
class QShortcut;
class QWindow;
class AppModel;
class AppStatus;
class ToolTipFilter;
class TempoComboBox;
class TimeSignatureComboBox;
class TimeComboBox;

using namespace PlaybackGlobal;

class PlaybackView final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing NOTIFY playbackChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY playbackChanged)
    Q_PROPERTY(bool buffering MEMBER m_engineBuffering NOTIFY bufferingChanged)
    Q_PROPERTY(bool looping READ looping NOTIFY loopChanged)
    Q_PROPERTY(bool autoPageTurn READ autoPageTurn NOTIFY autoPageTurnChanged)
    Q_PROPERTY(bool autoPageTurnAvailable READ autoPageTurnAvailable NOTIFY autoPageTurnChanged)

public:
    explicit PlaybackView(QObject *parent = nullptr);
    ~PlaybackView() override;
    [[nodiscard]] QQuickItem *quickTransportItem() const { return m_transport; }
    void setPresentationWindow(QWindow *surface);
    void refreshPopupFont();
    void retranslate();

signals:
    void playbackChanged();
    void bufferingChanged();
    void loopChanged();
    void autoPageTurnChanged();
    void setTempoTriggered(int tick, double tempo);
    void setTimeSignatureTriggered(int barIndex, int numerator, int denominator);
    void playTriggered();
    void pauseTriggered();
    void stopTriggered();
    void setPositionTriggered(double tick);

public slots:
    void updateView();
    void onTimelineChanged();
    void onPositionChanged(double tick);
    void onPlaybackStatusChanged(PlaybackStatus status);

    void toggleLoop();
    void toggleAutoPageTurn();
    void showHint(const QString &text, QQuickItem *source);

private:
    QList<QShortcut *> installShortcuts(QWindow *surface);
    bool playing() const { return m_status == Playing; }
    bool paused() const { return m_status == Paused; }
    bool looping() const;
    bool autoPageTurn() const;
    bool autoPageTurnAvailable() const;
    AppStatus *const m_appStatus;
    AppModel *const m_model;
    QQuickItem *m_transport = nullptr;
    ToolTipFilter *m_hint = nullptr;
    TempoComboBox *m_elTempo = nullptr;
    TimeSignatureComboBox *m_elTimeSignature = nullptr;
    TimeComboBox *m_elTime = nullptr;
    QList<QPointer<QShortcut>> m_presentationShortcuts;
    QMetaObject::Connection m_windowChanged;

    double m_tempo = 120;
    int m_numerator = 4;
    int m_denominator = 4;
    // Bar of the time signature point being edited, snapshotted when editing
    // starts because the playhead keeps moving during playback
    int m_signatureEditBar = 0;
    // Tick of the tempo point being edited, snapshotted for the same reason.
    int m_tempoEditTick = 0;
    int m_tick = 0;
    PlaybackStatus m_status = Stopped;
    bool m_engineBuffering = false;

    // Format the transport readout currently uses (persisted appearance option).
    [[nodiscard]] AppearanceOption::TimecodeFormat timecodeFormat() const;
    // Persist a format picked in the popup and apply it to the field.
    void applyTimecodeFormat(AppearanceOption::TimecodeFormat format);
    // Tick of the tempo point governing the playhead position.
    [[nodiscard]] int playheadTempoTick() const;
    // Sync the displayed tempo with the playhead's segment.
    void refreshTempoDisplay();
    // Bar of the point governing the playhead position
    [[nodiscard]] int playheadSignatureBar() const;
    // Sync the displayed time signature with the playhead's segment
    void refreshTimeSignatureDisplay();

    void updateTempoView();
    void updateTimeSignatureView();
    void updateTimeView();
};

#endif // PLAYBACKVIEW_H
