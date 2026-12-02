#include "PlaybackView.h"
#include <lite/Support/ObjectContext.h>

#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/ControlGroup.h>
#include "Controller/AppController.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Model/AppOptions/AppOptions.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include "Model/AppStatus/AppStatus.h"
#include <lite/GUI/Controls/InlineEditLabel.h>
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Utils/TimecodeFormatUtils.h"
#include "Utils/FontManager.h"
#include "TempoComboBox.h"
#include "TimeComboBox.h"
#include "TimeSignatureComboBox.h"
#include "Global/AppGlobal.h"
#include "UI/Views/Common/EditorShortcutUtils.h"

#include <QColor>
#include <QEvent>
#include <QHBoxLayout>
#include <QLocale>
#include <QQuickItem>
#include <QQuickWidget>

#include <cmath>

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

PlaybackView::PlaybackView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);

    // Apply music font to time-related UI elements
    const QFont musicFont = FontManager::instance().musicUIFont(13);

    m_elTempo = new TempoComboBox;
    m_elTempo->setObjectName("elTempo");
    m_elTempo->setEditRole(InlineEditLabel::Tempo);
    m_elTempo->setTempo(m_tempo);
    m_elTempo->setAlignment(Qt::AlignCenter);
    m_elTempo->setDisplayFont(musicFont);
    m_elTempo->setTextMargins({12, 0, 12, 0});
    m_elTempo->setFixedHeight(m_contentHeight);
    m_elTempo->setCommitValidator([](const QString &text) {
        bool ok = false;
        const auto value = QLocale().toDouble(text.trimmed(), &ok);
        return ok && std::isfinite(value) && value > 0.0;
    });

    m_elTimeSignature = new TimeSignatureComboBox;
    m_elTimeSignature->setObjectName("elTimeSignature");
    m_elTimeSignature->setEditRole(InlineEditLabel::TimeSignature);
    m_elTimeSignature->setAlignment(Qt::AlignCenter);
    m_elTimeSignature->setTimeSignature(m_numerator, m_denominator);
    m_elTimeSignature->setDisplayFont(musicFont);
    m_elTimeSignature->setTextMargins({12, 0, 12, 0});
    m_elTimeSignature->setFixedHeight(m_contentHeight);
    m_elTimeSignature->setCommitValidator([](const QString &text) {
        const auto parts = text.trimmed().split('/');
        if (parts.size() != 2)
            return false;
        bool numeratorOk = false;
        bool denominatorOk = false;
        const auto numerator = QLocale().toInt(parts.at(0).trimmed(), &numeratorOk);
        const auto denominator = QLocale().toInt(parts.at(1).trimmed(), &denominatorOk);
        return numeratorOk && denominatorOk && numerator > 0 && denominator > 0 &&
               (denominator & (denominator - 1)) == 0;
    });

    m_transport = new QQuickWidget(this);
    m_transport->setObjectName(QStringLiteral("playbackButtons"));
    m_transport->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_transport->setFocusPolicy(Qt::StrongFocus);
    m_transport->setClearColor(Qt::transparent);
    installEditorQuickIcons(*m_transport->engine());
    m_hint = new ToolTipFilter(m_transport);
    m_transport->setInitialProperties({
        {"colors",   transportColors()},
        {"labels",   transportLabels()},
        {"embedded", true             }
    });
    m_transport->setSource(QUrl(QStringLiteral("qrc:/ui/TransportButtons.qml")));
    if (auto *buttons = m_transport->rootObject()) {
        m_transport->setFixedSize(qRound(buttons->implicitWidth()),
                                  qRound(buttons->implicitHeight()));
        addQuickWidgetBackground(*m_transport, *buttons, [buttons](QPointF point) {
            buttons->setProperty("windowOrigin", point);
        });
        connect(buttons, SIGNAL(stopRequested()), this, SIGNAL(stopTriggered()));
        connect(buttons, SIGNAL(playRequested()), this, SIGNAL(playTriggered()));
        connect(buttons, SIGNAL(pauseRequested()), this, SIGNAL(pauseTriggered()));
        connect(buttons, SIGNAL(loopRequested()), this, SLOT(toggleLoop()));
        connect(buttons, SIGNAL(autoPageTurnRequested()), this, SLOT(toggleAutoPageTurn()));
        connect(buttons, SIGNAL(hintRequested(QString)), this, SLOT(showTransportHint(QString)));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, buttons,
                [buttons] { buttons->setProperty("colors", transportColors()); });
    }
    EditorShortcutUtils::addWindow(this, QKeySequence(Qt::Key_Space), this, [this] {
        if (m_status == Playing)
            emit pauseTriggered();
        else
            emit playTriggered();
    });
    EditorShortcutUtils::addWindow(this, QKeySequence(Qt::ALT | Qt::Key_L), this,
                                   &PlaybackView::toggleLoop);

    m_elTime = new TimeComboBox;
    m_elTime->setObjectName("elTime");
    m_elTime->setEditRole(InlineEditLabel::PlaybackPosition);
    m_elTime->setAlignment(Qt::AlignCenter);
    m_elTime->setFormat(timecodeFormat());
    m_elTime->setPosition(m_tick);
    m_elTime->setDisplayFont(musicFont);
    m_elTime->setTextMargins({12, 0, 12, 0});
    m_elTime->setFixedHeight(m_contentHeight);
    m_elTime->setCommitValidator([](const QString &text) {
        int tick = 0;
        return TimecodeFormatUtils::parsePosition(appModel->timeline(), text,
                                                  appOptions->appearance()->timecodeFormat, &tick);
    });

    connect(m_elTempo, &TempoComboBox::popupAboutToShow, this,
            [this] { m_tempoEditTick = playheadTempoTick(); });
    connect(m_elTempo, &InlineEditLabel::editingStarted, this,
            [this] { m_tempoEditTick = playheadTempoTick(); });
    connect(m_elTempo, &TempoComboBox::tempoChanged, this, [this](double tempo) {
        if (appModel->timeline().tempoAt(m_tempoEditTick) != tempo)
            emit setTempoTriggered(m_tempoEditTick, tempo);
        refreshTempoDisplay();
        // The popup may have edited a marker behind the current playhead.
        updateTempoView();
    });

    connect(m_elTimeSignature, &TimeSignatureComboBox::popupAboutToShow, this,
            [this] { m_signatureEditBar = playheadSignatureBar(); });
    connect(m_elTimeSignature, &InlineEditLabel::editingStarted, this,
            [this] { m_signatureEditBar = playheadSignatureBar(); });
    connect(m_elTimeSignature, &TimeSignatureComboBox::timeSignatureChanged, this,
            [this](int numerator, int denominator) {
                if (m_numerator != numerator || m_denominator != denominator) {
                    m_numerator = numerator;
                    m_denominator = denominator;
                    emit setTimeSignatureTriggered(m_signatureEditBar, numerator, denominator);
                }
                updateTimeSignatureView();
            });
    connect(m_elTime, &TimeComboBox::positionSubmitted, this,
            [this](const int tick) { emit setPositionTriggered(tick); });
    connect(m_elTime, &TimeComboBox::formatChanged, this, &PlaybackView::applyTimecodeFormat);
    auto transportLayout = new QHBoxLayout;
    transportLayout->addWidget(m_transport);
    transportLayout->addWidget(m_elTime);
    transportLayout->setSpacing(1);
    transportLayout->setContentsMargins({});

    auto transportWidget = new ControlGroup;
    transportWidget->setLayout(transportLayout);

    auto scoreGlobalLayout = new QHBoxLayout;
    scoreGlobalLayout->addWidget(m_elTempo);
    scoreGlobalLayout->addWidget(m_elTimeSignature);
    scoreGlobalLayout->setSpacing(1);
    scoreGlobalLayout->setContentsMargins({});

    auto scoreGlobalWidget = new ControlGroup;
    scoreGlobalWidget->setLayout(scoreGlobalLayout);

    auto mainLayout = new QHBoxLayout;
    mainLayout->addWidget(transportWidget);
    mainLayout->addWidget(scoreGlobalWidget);
    mainLayout->setContentsMargins({});
    mainLayout->setSpacing(6);
    setLayout(mainLayout);

    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    connect(this, &PlaybackView::setTempoTriggered, appController, &AppController::onSetTempoAt);
    connect(this, &PlaybackView::setTimeSignatureTriggered, appController,
            &AppController::onSetTimeSignatureAt);
    connect(this, &PlaybackView::playTriggered, playbackController, &PlaybackController::play);
    connect(this, &PlaybackView::pauseTriggered, playbackController, &PlaybackController::pause);
    connect(this, &PlaybackView::stopTriggered, playbackController, &PlaybackController::stop);
    connect(this, &PlaybackView::setPositionTriggered, playbackController, [](int tick) {
        playbackController->setLastPosition(tick);
        playbackController->setPosition(tick);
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
    return appModel->timeline().nearestTickWithTempoTo(qMax(0, m_tick));
}

void PlaybackView::refreshTempoDisplay() {
    const double tempo = appModel->timeline().tempoAt(qMax(0, m_tick));
    if (m_tempo == tempo)
        return;
    m_tempo = tempo;
    updateTempoView();
}

int PlaybackView::playheadSignatureBar() const {
    const auto &timeline = appModel->timeline();
    const int bar = timeline.tickToTime(qMax(0, m_tick)).measure;
    return timeline.nearestBarWithTimeSignatureTo(qMax(0, bar));
}

void PlaybackView::refreshTimeSignatureDisplay() {
    const auto &timeline = appModel->timeline();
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
    m_elTime->setFormat(timecodeFormat());
}

void PlaybackView::updatePlaybackControlView() {
    if (auto *buttons = m_transport->rootObject()) {
        buttons->setProperty("playing", m_status == Playing);
        buttons->setProperty("paused", m_status == Paused);
    }
}

void PlaybackView::toggleLoop() {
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
    editorViewController->setTrackAutoPageTurn(!appStatus->trackAutoPageTurnEnabled);
}

void PlaybackView::updateLoopButtonView() {
    if (auto *buttons = m_transport->rootObject())
        buttons->setProperty("looping", appStatus->loopSettings.get().enabled);
}

void PlaybackView::updateAutoPageTurnButtonView() {
    if (auto *buttons = m_transport->rootObject()) {
        buttons->setProperty("autoPageTurn", bool(appStatus->trackAutoPageTurnEnabled));
        buttons->setProperty("autoPageTurnAvailable", bool(appStatus->trackAutoPageTurnAvailable));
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
