#ifndef PLAYBACKVIEW_H
#define PLAYBACKVIEW_H

#include <QVariantMap>
#include <QPointer>
#include <QWidget>

#include "Global/PlaybackGlobal.h"
#include "Model/AppOptions/Options/AppearanceOption.h"
#include "TitleBarSections.h"

class QQuickWidget;
class QQuickItem;
class QShortcut;
class QWindow;
class AppModel;
class ToolTipFilter;
class TempoComboBox;
class TimeSignatureComboBox;
class TimeComboBox;

using namespace PlaybackGlobal;

class PlaybackView final : public QWidget {
    Q_OBJECT
public:
    explicit PlaybackView(QWidget *parent = nullptr);
    ~PlaybackView() override;
    [[nodiscard]] QQuickWidget *quickTransportWidget() const { return m_transport; }
    void setPresentationWindow(QWindow *surface);

signals:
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

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private slots:
    void toggleLoop();
    void toggleAutoPageTurn();
    void showTransportHint(const QString &text);

private:
    QList<QShortcut *> installShortcuts(QWindow *surface = nullptr);
    [[nodiscard]] QVariantMap transportLabels() const;
    AppModel *const m_model;
    QQuickWidget *m_transport = nullptr;
    QQuickItem *m_buttons = nullptr;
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
    void updatePlaybackControlView();
    void updateLoopButtonView();
    void updateAutoPageTurnButtonView();
};

#endif // PLAYBACKVIEW_H
