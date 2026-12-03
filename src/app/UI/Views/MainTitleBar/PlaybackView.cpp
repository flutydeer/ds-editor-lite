#include "PlaybackView.h"
#include "TitleBarQuickView.h"
#include <lite/Support/ObjectContext.h>

#include "UI/Utils/QuickIconProvider.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include "Controller/AppController.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include "Utils/FontManager.h"
#include "TempoComboBox.h"
#include "TimeComboBox.h"
#include "TimeSignatureComboBox.h"
#include "Global/AppGlobal.h"
#include "UI/Views/Common/EditorShortcutUtils.h"

#include <QColor>
#include <QEvent>
#include <QHBoxLayout>
#include <QQuickItem>
#include <QQuickWidget>
#include <utility>


namespace {
    QVariantMap transportColors() {
        const auto *theme = ThemeManager::instance();
        return {
            {"icon",         theme->semanticColor(QStringLiteral("icon.primary"))                },
            {"disabledIcon", theme->semanticColor(QStringLiteral("icon.disabled"))               },
            {"accent",       theme->semanticColor(QStringLiteral("accent.default"))              },
            {"warning",      theme->semanticColor(QStringLiteral("status.warning"))              },
            {"fill",         theme->semanticColor(QStringLiteral("surface.raised"))              },
            {"hover",        theme->semanticColor(QStringLiteral("control.fill.hover"))          },
            {"pressed",      theme->semanticColor(QStringLiteral("control.fill.pressed"))        },
            {"playing",      theme->semanticColor(QStringLiteral("playback.control.playingFill"))},
            {"paused",       theme->semanticColor(QStringLiteral("playback.control.pausedFill")) },
            {"selection",    theme->semanticColor(QStringLiteral("selection.fill"))              },
            {"unavailable",  theme->semanticColor(QStringLiteral("control.fill.disabled"))       }
        };
    }
}

PlaybackView::PlaybackView(QWidget *parent) : QWidget(parent), m_model(appModel) {
    setAttribute(Qt::WA_StyledBackground);
    ObjectContext::bind(this);

    m_transport = new QQuickWidget(this);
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

    m_transport->setObjectName(QStringLiteral("playbackButtons"));
    m_transport->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_transport->setFocusPolicy(Qt::StrongFocus);
    m_transport->setClearColor(Qt::transparent);
    installEditorQuickIcons(*m_transport->engine());
    m_hint = new ToolTipFilter(m_transport);
    m_transport->setInitialProperties({
        {"colors",      transportColors()                     },
        {"labels",      transportLabels()                     },
        {"fieldColors", TransportPopupWindow::colors()        },
        {"time",        QVariant::fromValue(m_elTime)         },
        {"tempo",       QVariant::fromValue(m_elTempo)        },
        {"meter",       QVariant::fromValue(m_elTimeSignature)},
        {"musicFont",   musicFont                             },
        {"readoutFont", readoutFont                           }
    });
    m_transport->setSource(QUrl(QStringLiteral("qrc:/ui/TransportBar.qml")));
    if (auto *bar = m_transport->rootObject()) {
        const auto resizeBar = [this, bar] {
            m_transport->setFixedSize(qCeil(bar->implicitWidth()), qCeil(bar->implicitHeight()));
            updateGeometry();
        };
        connect(bar, &QQuickItem::implicitWidthChanged, this, resizeBar);
        connect(bar, &QQuickItem::implicitHeightChanged, this, resizeBar);
        resizeBar();
        TitleBarQuickView::addWidgetBackground(*m_transport, *bar);
        m_windowChanged = connect(bar, &QQuickItem::windowChanged, this, [this, bar] {
            m_hint->setHovered(false);
            auto *surface = bar->window() == m_transport->quickWindow()
                                ? nullptr
                                : TitleBarQuickView::visualWindow(*bar);
            for (auto *popup : findChildren<TransportPopupWindow *>())
                popup->setPresentationOwner(surface);
        });
        m_buttons = bar->property("buttons").value<QQuickItem *>();
        connect(m_buttons, SIGNAL(stopRequested()), this, SIGNAL(stopTriggered()));
        connect(m_buttons, SIGNAL(playRequested()), this, SIGNAL(playTriggered()));
        connect(m_buttons, SIGNAL(pauseRequested()), this, SIGNAL(pauseTriggered()));
        connect(m_buttons, SIGNAL(loopRequested()), this, SLOT(toggleLoop()));
        connect(m_buttons, SIGNAL(autoPageTurnRequested()), this, SLOT(toggleAutoPageTurn()));
        connect(m_buttons, SIGNAL(hintRequested(QString)), this, SLOT(showTransportHint(QString)));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, bar, [bar] {
            bar->setProperty("colors", transportColors());
            bar->setProperty("fieldColors", TransportPopupWindow::colors());
        });
    }
    installShortcuts();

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
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_transport);

    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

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
                if (auto *buttons = m_transport->rootObject())
                    buttons->setProperty("labels", transportLabels());
            });
    connect(appModel, &AppModel::modelChanged, this, &PlaybackView::updateView);
    connect(appModel, &AppModel::timelineChanged, this, &PlaybackView::onTimelineChanged);
    connect(appStatus, &AppStatus::loopSettingsChanged, this, [this] { updateLoopButtonView(); });
    connect(appStatus, &AppStatus::trackAutoPageTurnEnabledChanged, this,
            [this] { updateAutoPageTurnButtonView(); });
    connect(appStatus, &AppStatus::trackAutoPageTurnAvailabilityChanged, this,
            [this] { updateAutoPageTurnButtonView(); });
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
    updatePlaybackControlView();
    updateLoopButtonView();
    updateAutoPageTurnButtonView();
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
    updatePlaybackControlView();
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

void PlaybackView::updatePlaybackControlView() {
    if (m_buttons) {
        m_buttons->setProperty("playing", m_status == Playing);
        m_buttons->setProperty("paused", m_status == Paused);
    }
}

PlaybackView::~PlaybackView() {
    disconnect(m_windowChanged);
    setPresentationWindow(nullptr);
}

QList<QShortcut *> PlaybackView::installShortcuts(QWindow *surface) {
    const auto install = [this](auto *owner) -> QList<QShortcut *> {
        return {
            EditorShortcutUtils::addWindow(owner, QKeySequence(Qt::Key_Space), this, [this] {
                if (m_status == Playing)
                    emit pauseTriggered();
                else
                    emit playTriggered();
            }),
            EditorShortcutUtils::addWindow(owner, QKeySequence(Qt::ALT | Qt::Key_L), this,
                                           &PlaybackView::toggleLoop)
        };
    };
    return surface ? install(surface) : install(this);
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
    auto settings = appStatus->loopSettings.get();
    settings.enabled = !settings.enabled;
    if (settings.enabled && settings.length == 0) {
        const int currentTick = static_cast<int>(playbackController->position());
        const int barTicks = AppGlobal::ticksPerWholeNote * m_numerator / m_denominator;
        settings.start = currentTick / barTicks * barTicks;
        settings.length = barTicks;
    }
    playbackController->setLoopSettings(settings);
}

void PlaybackView::toggleAutoPageTurn() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    editorViewController->setTrackAutoPageTurn(!appStatus->trackAutoPageTurnEnabled);
}

void PlaybackView::updateLoopButtonView() {
    if (m_buttons)
        m_buttons->setProperty("looping", appStatus->loopSettings.get().enabled);
}

void PlaybackView::updateAutoPageTurnButtonView() {
    if (m_buttons) {
        m_buttons->setProperty("autoPageTurn", bool(appStatus->trackAutoPageTurnEnabled));
        m_buttons->setProperty("autoPageTurnAvailable",
                               bool(appStatus->trackAutoPageTurnAvailable));
    }
}

QVariantMap PlaybackView::transportLabels() const {
    return {
        {"stop",         tr("Stop")                                                  },
        {"play",         tr("Play")                                                  },
        {"playHint",     m_engineBuffering ? tr("Waiting for synthesis") : tr("Play")},
        {"pause",        tr("Pause")                                                 },
        {"loop",         tr("Loop")                                                  },
        {"autoPageTurn", tr("Auto Page Turn")                                        }
    };
}

void PlaybackView::showTransportHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true);
    }
}

void PlaybackView::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (m_transport && m_transport->rootObject()) {
        if (event->type() == QEvent::LanguageChange)
            m_transport->rootObject()->setProperty("labels", transportLabels());
        else if (event->type() == QEvent::EnabledChange)
            m_transport->rootObject()->setEnabled(isEnabled());
    }
}

void PlaybackView::hideEvent(QHideEvent *event) {
    m_hint->setHovered(false);
    QWidget::hideEvent(event);
}
