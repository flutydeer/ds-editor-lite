#include "PlaybackView.h"
#include <lite/Support/ObjectContext.h>

#include "TitleBarItem.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include "Controller/AppController.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include "Utils/FontManager.h"
#include "TempoComboBox.h"
#include "TimeComboBox.h"
#include "TimeSignatureComboBox.h"
#include "UI/Views/Common/EditorShortcutUtils.h"

#include <QEvent>
#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <utility>

PlaybackView::PlaybackView(QObject *parent)
    : QObject(parent), m_appStatus(appStatus), m_model(appModel), m_hint(new ToolTipFilter(this)) {
    ObjectContext::bind(this);

    const QFont musicFont = FontManager::instance().musicUIFont(13);
    QFont readoutFont(musicFont);
    readoutFont.setPixelSize(14);
    readoutFont.setBold(true);

    m_elTempo = new TempoComboBox(this);
    m_elTempo->setObjectName(QStringLiteral("elTempo"));
    m_elTempo->setTempo(m_tempo);
    m_elTimeSignature = new TimeSignatureComboBox(this);
    m_elTimeSignature->setObjectName(QStringLiteral("elTimeSignature"));
    m_elTimeSignature->setTimeSignature(m_numerator, m_denominator);
    m_elTime = new TimeComboBox(this);
    m_elTime->setObjectName(QStringLiteral("elTime"));
    m_elTime->setFormat(timecodeFormat());
    m_elTime->setPosition(m_tick);

    installEditorQuickIcons(sharedEditorQmlEngine());
    m_transport = createTitleBarItem(QUrl(QStringLiteral("qrc:/ui/TransportBar.qml")), *this, {
        {"playback",    QVariant::fromValue(this)             },
        {"time",        QVariant::fromValue(m_elTime)         },
        {"tempo",       QVariant::fromValue(m_elTempo)        },
        {"meter",       QVariant::fromValue(m_elTimeSignature)},
        {"musicFont",   musicFont                             },
        {"readoutFont", readoutFont                           }
    });
    m_transport->setObjectName(QStringLiteral("playbackButtons"));
    m_windowChanged = connect(m_transport, &QQuickItem::windowChanged, this,
                              [this](QQuickWindow *window) {
        m_hint->setHovered(false);
        for (auto *popup : findChildren<TransportPopupWindow *>())
            popup->setPresentationAnchor(window ? m_transport : nullptr);
    });
    connect(m_transport, &QQuickItem::visibleChanged, this, [this] {
        if (!m_transport->isVisible())
            m_hint->setHovered(false);
    });
    connect(m_elTempo, &TempoComboBox::popupAboutToShow, this,
            [this] { m_tempoEditTick = playheadTempoTick(); });
    connect(m_elTempo, &PopupInlineEditLabel::editingStarted, this,
            [this] { m_tempoEditTick = playheadTempoTick(); });
    ObjectContext::connect(m_elTempo, &TempoComboBox::tempoChanged, this, [this](double tempo) {
        if (m_model->timeline().tempoAt(m_tempoEditTick) != tempo)
            emit setTempoTriggered(m_tempoEditTick, tempo);
        refreshTempoDisplay();
        // The popup may have edited a marker behind the current playhead.
        updateTempoView();
    });

    connect(m_elTimeSignature, &TimeSignatureComboBox::popupAboutToShow, this,
            [this] { m_signatureEditBar = playheadSignatureBar(); });
    connect(m_elTimeSignature, &PopupInlineEditLabel::editingStarted, this,
            [this] { m_signatureEditBar = playheadSignatureBar(); });
    ObjectContext::connect(
        m_elTimeSignature, &TimeSignatureComboBox::timeSignatureChanged, this,
        [this](int numerator, int denominator) {
            const auto previous = m_model->timeline().timeSignatureAt(m_signatureEditBar);
            if (previous.numerator != numerator || previous.denominator != denominator)
                emit setTimeSignatureTriggered(m_signatureEditBar, numerator, denominator);
            refreshTimeSignatureDisplay();
            updateTimeSignatureView();
        });
    ObjectContext::connect(m_elTime, &TimeComboBox::positionSubmitted, this,
                           [this](const int tick) { emit setPositionTriggered(tick); });
    ObjectContext::connect(m_elTime, &TimeComboBox::formatChanged, this,
                           &PlaybackView::applyTimecodeFormat);
    connect(this, &PlaybackView::setTempoTriggered, appController, &AppController::onSetTempoAt);
    connect(this, &PlaybackView::setTimeSignatureTriggered, appController,
            &AppController::onSetTimeSignatureAt);
    ObjectContext::connect(this, &PlaybackView::playTriggered, playbackController,
                           &PlaybackController::play);
    ObjectContext::connect(this, &PlaybackView::pauseTriggered, playbackController,
                           &PlaybackController::pause);
    ObjectContext::connect(this, &PlaybackView::stopTriggered, playbackController,
                           &PlaybackController::stop);
    auto *playback = playbackController;
    ObjectContext::connect(this, &PlaybackView::setPositionTriggered, playback, [playback](int tick) {
        playback->setLastPosition(tick);
        playback->setPosition(tick);
    });
    connect(playbackController, &PlaybackController::playbackStatusChanged, this,
            &PlaybackView::onPlaybackStatusChanged);
    connect(playbackController, &PlaybackController::positionChanged, this,
            &PlaybackView::onPositionChanged);
    connect(playbackController, &PlaybackController::engineBufferingChanged, this,
            [this](const bool buffering) {
                m_engineBuffering = buffering;
                emit bufferingChanged();
            });
    connect(appModel, &AppModel::modelChanged, this, &PlaybackView::updateView);
    connect(appModel, &AppModel::timelineChanged, this, &PlaybackView::onTimelineChanged);
    connect(m_appStatus, &AppStatus::loopSettingsChanged, this, &PlaybackView::loopChanged);
    connect(m_appStatus, &AppStatus::trackAutoPageTurnEnabledChanged, this,
            &PlaybackView::autoPageTurnChanged);
    connect(m_appStatus, &AppStatus::trackAutoPageTurnAvailabilityChanged, this,
            &PlaybackView::autoPageTurnChanged);
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](const AppOptionsGlobal::Option option) {
                               if (option != AppOptionsGlobal::All &&
                                   option != AppOptionsGlobal::Appearance)
                                   return;
                               m_elTime->setFormat(timecodeFormat());
                               updateTimeView();
                           });
    updateView();
}

void PlaybackView::updateView() {
    m_tick = static_cast<int>(playbackController->position());
    m_status = playbackController->playbackStatus();

    refreshTempoDisplay();
    refreshTimeSignatureDisplay();
    updateTimeSignatureView();
    updateTimeView();
    emit playbackChanged();
    emit loopChanged();
    emit autoPageTurnChanged();
}

void PlaybackView::onTimelineChanged() {
    refreshTempoDisplay();
    refreshTimeSignatureDisplay();
    updateTimeView();
}

void PlaybackView::onPositionChanged(double tick) {
    m_tick = static_cast<int>(tick);
    updateTimeView();
    refreshTempoDisplay();
    refreshTimeSignatureDisplay();
}

void PlaybackView::onPlaybackStatusChanged(PlaybackStatus status) {
    m_status = status;
    emit playbackChanged();
}

AppearanceOption::TimecodeFormat PlaybackView::timecodeFormat() const {
    return appOptions->appearance()->timecodeFormat;
}

void PlaybackView::applyTimecodeFormat(const AppearanceOption::TimecodeFormat format) {
    auto *option = appOptions->appearance();
    if (option->timecodeFormat == format)
        return;
    option->timecodeFormat = format;
    // The field already switched to the new readout; persisting is best effort,
    // a failed write keeps the session's choice until the next save.
    appOptions->saveAndNotify(AppOptionsGlobal::Appearance);
}

int PlaybackView::playheadTempoTick() const {
    return m_model->timeline().nearestTickWithTempoTo(qMax(0, m_tick));
}

void PlaybackView::refreshTempoDisplay() {
    const double tempo = m_model->timeline().tempoAt(qMax(0, m_tick));
    if (m_tempo == tempo)
        return;
    m_tempo = tempo;
    updateTempoView();
}

int PlaybackView::playheadSignatureBar() const {
    const auto &timeline = m_model->timeline();
    const int bar = timeline.tickToTime(qMax(0, m_tick)).measure;
    return timeline.nearestBarWithTimeSignatureTo(qMax(0, bar));
}

void PlaybackView::refreshTimeSignatureDisplay() {
    const auto &timeline = m_model->timeline();
    const int bar = timeline.tickToTime(qMax(0, m_tick)).measure;
    const auto signature = timeline.timeSignatureAt(qMax(0, bar));
    if (m_numerator == signature.numerator && m_denominator == signature.denominator)
        return;
    m_numerator = signature.numerator;
    m_denominator = signature.denominator;
    updateTimeSignatureView();
}

void PlaybackView::updateTempoView() {
    m_elTempo->setTempo(m_tempo);
}

void PlaybackView::updateTimeSignatureView() {
    m_elTimeSignature->setTimeSignature(m_numerator, m_denominator);
}

void PlaybackView::updateTimeView() {
    m_elTime->setPosition(m_tick);
}

void PlaybackView::showHint(const QString &text, QQuickItem *source) {
    m_hint->updateHint(text, source);
}

PlaybackView::~PlaybackView() {
    disconnect(m_windowChanged);
    setPresentationWindow(nullptr);
    delete m_transport;
}

QList<QShortcut *> PlaybackView::installShortcuts(QWindow *surface) {
    return {
        EditorShortcutUtils::addWindow(surface, QKeySequence(Qt::Key_Space), this, [this] {
            if (m_status == Playing)
                emit pauseTriggered();
            else
                emit playTriggered();
        }),
        EditorShortcutUtils::addWindow(surface, QKeySequence(Qt::ALT | Qt::Key_L), this,
                                       &PlaybackView::toggleLoop)
    };
}

void PlaybackView::setPresentationWindow(QWindow *surface) {
    for (const auto &shortcut : std::as_const(m_presentationShortcuts))
        delete shortcut.data();
    m_presentationShortcuts.clear();
    if (surface) {
        for (auto *shortcut : installShortcuts(surface))
            m_presentationShortcuts.append(shortcut);
    }
}

void PlaybackView::toggleLoop() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto settings = m_appStatus->loopSettings.get();
    settings.enabled = !settings.enabled;
    if (settings.enabled && settings.length == 0) {
        const auto &timeline = m_model->timeline();
        const int currentTick = static_cast<int>(playbackController->position());
        const int bar = timeline.tickToTime(qMax(0, currentTick)).measure;
        settings.start = timeline.barToTick(bar);
        settings.length = timeline.timeSignatureAt(bar).ticksPerBar();
    }
    playbackController->setLoopSettings(settings);
}

void PlaybackView::toggleAutoPageTurn() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    editorViewController->setTrackAutoPageTurn(!autoPageTurn());
}

bool PlaybackView::looping() const { return m_appStatus->loopSettings.get().enabled; }
bool PlaybackView::autoPageTurn() const { return m_appStatus->trackAutoPageTurnEnabled.get(); }
bool PlaybackView::autoPageTurnAvailable() const {
    return m_appStatus->trackAutoPageTurnAvailable.get();
}

void PlaybackView::retranslate() {
    QEvent languageChanged(QEvent::LanguageChange);
    QCoreApplication::sendEvent(this, &languageChanged);
}

void PlaybackView::refreshPopupFont() {
    QEvent fontChanged(QEvent::FontChange);
    QCoreApplication::sendEvent(this, &fontChanged);
}
