#include "ChannelView.h"

#include "AppContext.h"
#include "Controller/AppController.h"
#include "Controller/TrackController.h"
#include "Modules/Audio/AudioContext.h"
#include "UI/Utils/AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QLocale>
#include <algorithm>
#include <cmath>

ChannelView::ChannelView(Track *track, QObject *parent)
    : QObject(parent), ITrack(track ? track->id() : -1), m_context(SingletonRegistry::current()),
      m_track(track), m_master(!track) {
    if (track) {
        connect(track, &Track::propertyChanged, this, &ChannelView::synchronize);
        synchronize();
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ChannelView::colorsChanged);
}

Track &ChannelView::context() const {
    return *m_track;
}

void ChannelView::synchronize() {
    if (!m_track)
        return;
    const SingletonRegistry::Scope scope(m_context);
    setName(m_track->name());
    setControl(m_track->control());
    emit colorsChanged();
}

int ChannelView::colorIndex() const {
    return m_track ? m_track->colorIndex() : 0;
}

void ChannelView::setColorIndex(int index) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_track)
        trackController->changeTrackColor(m_track->id(), index);
}

void ChannelView::setName(const QString &name) {
    if (m_name != name) {
        m_name = name;
        emit nameChanged();
    }
}

void ChannelView::setControl(const TrackControl &control) {
    if (gain() == control.gain() && pan() == control.pan() && muted() == control.mute() &&
        solo() == control.solo())
        return;
    m_control = control;
    emit controlChanged();
}

void ChannelView::setLevels(LevelMeterViewModel *levels) {
    if (m_levels != levels) {
        m_levels = levels;
        emit levelsChanged();
    }
}

QColor ChannelView::activeColor() const {
    const SingletonRegistry::Scope scope(m_context);
    return m_master ? QColor(155, 186, 255) : AppColorPalette::instance()->baseColor(colorIndex());
}

QColor ChannelView::indexColor() const {
    const SingletonRegistry::Scope scope(m_context);
    return AppColorPalette::instance()->trackHeaderColor(colorIndex());
}

QColor ChannelView::indexTextColor() const {
    const SingletonRegistry::Scope scope(m_context);
    return AppColorPalette::instance()->clipForeground(colorIndex());
}

void ChannelView::previewGain(double gain) {
    const SingletonRegistry::Scope scope(m_context);
    auto *audio = audioContext;
    if (!audio)
        return;
    if (m_master)
        audio->handleMasterGainSliderMoved(gain);
    else if (m_track)
        audio->handleGainSliderMoved(m_track, gain);
}

void ChannelView::previewPan(double pan) {
    const SingletonRegistry::Scope scope(m_context);
    auto *audio = audioContext;
    if (!audio)
        return;
    if (m_master)
        audio->handleMasterPanSliderMoved(pan);
    else if (m_track)
        audio->handlePanSliderMoved(m_track, pan);
}

void ChannelView::submit(const TrackControl &control) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_master) {
        appController->editMasterControl(control);
    } else if (m_track) {
        Track::TrackProperties properties(*m_track);
        properties.gain = control.gain();
        properties.pan = control.pan();
        properties.mute = control.mute();
        properties.solo = control.solo();
        trackController->changeTrackProperty(properties);
    }
}

void ChannelView::commitGain(double gain) {
    if (!std::isfinite(gain))
        return;
    auto edited = m_control;
    edited.setGain(std::clamp(gain, -54., 6.));
    submit(edited);
}

void ChannelView::commitPan(double pan) {
    if (!std::isfinite(pan))
        return;
    auto edited = m_control;
    edited.setPan(std::clamp(pan, -1., 1.));
    submit(edited);
}

void ChannelView::toggleMute() {
    auto edited = m_control;
    edited.setMute(!muted());
    submit(edited);
}

void ChannelView::toggleSolo() {
    auto edited = m_control;
    edited.setSolo(!solo());
    submit(edited);
}

void ChannelView::resetClip() {
    if (m_levels)
        m_levels->resetClip();
}

void ChannelView::submitValue(bool pan, const QString &text) {
    double value;
    if (pan) {
        if (tryParsePanValue(text, value))
            commitPan(value);
    } else if (tryParseGainValue(text, value)) {
        commitGain(value);
    }
}

QString ChannelView::gainText(double gain) const {
    return gainValueToString(gain);
}

QString ChannelView::panText(double pan) const {
    return panValueToString(pan);
}

QString ChannelView::gainValueToString(double gain) {
    if (gain <= -54.0)
        return "-∞";

    if (qAbs(gain) < 0.05)
        return QLocale().toString(0.0, 'f', 1);

    const QString absVal = QLocale().toString(qAbs(gain), 'f', 1);
    QString sign;

    if (gain > 0.05)
        sign = "+";
    else if (gain < -0.05)
        sign = "-";

    return sign + absVal;
}

QString ChannelView::panValueToString(double pan) {
    if (pan <= -0.995) {
        return "L" + QLocale().toString(100);
    }
    if (pan >= 0.995) {
        return "R" + QLocale().toString(100);
    }
    if (qAbs(pan) < 0.005) {
        return "C";
    }
    if (pan < 0) {
        return "L" + QLocale().toString(qRound(-pan * 100));
    }
    return "R" + QLocale().toString(qRound(pan * 100));
}

bool ChannelView::tryParseGainValue(const QString &text, double &gain) {
    const auto value = text.trimmed();
    if (value == QStringLiteral("-∞")) {
        gain = -54.0;
        return true;
    }
    bool ok = false;
    const auto parsed = QLocale().toDouble(value, &ok);
    if (!ok || !std::isfinite(parsed))
        return false;
    gain = parsed;
    return true;
}

bool ChannelView::tryParsePanValue(const QString &text, double &pan) {
    const auto panStr = text.trimmed();
    if (panStr.isEmpty()) {
        return false;
    }

    if (panStr.startsWith('L', Qt::CaseInsensitive)) {
        const QString numStr = panStr.mid(1).trimmed();
        bool ok = false;
        const double value = QLocale().toDouble(numStr, &ok);
        if (ok && value >= 0.0 && value <= 100.0) {
            pan = -value / 100.0;
            return true;
        }
    } else if (panStr.startsWith('R', Qt::CaseInsensitive)) {
        const QString numStr = panStr.mid(1).trimmed();
        bool ok = false;
        const double value = QLocale().toDouble(numStr, &ok);
        if (ok && value >= 0.0 && value <= 100.0) {
            pan = value / 100.0;
            return true;
        }
    } else if (panStr.compare("C", Qt::CaseInsensitive) == 0) {
        pan = 0.0;
        return true;
    }

    bool ok = false;
    const double value = QLocale().toDouble(panStr, &ok);
    if (ok && std::isfinite(value)) {
        if (value < -100.0) {
            pan = -1.0;
        } else if (value > 100.0) {
            pan = 1.0;
        } else {
            pan = value / 100.0;
        }
        return true;
    }

    return false;
}
