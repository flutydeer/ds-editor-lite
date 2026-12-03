#include "MidiPage.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/MidiSystem.h"
#include "Modules/Audio/utils/MidiInputNoteMonitor.h"
#include "Modules/Audio/utils/MidiPortList.h"
#include "Modules/Audio/utils/SettingPagesSynthHelper.h"
#include "UI/Controls/HorizontalPianoKeyboardView.h"
#include "UI/Controls/EnvelopeCurveView.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Utils/AppColorPalette.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QCoreApplication>
#include <QQuickItem>

MidiPage::MidiPage(QWidget *host)
    : OptionPageModel(host, AppOptionsGlobal::Midi), m_preview(new SettingPageSynthHelper(this)),
      m_monitor(new MidiInputNoteMonitor(this)) {
    auto *midi = AudioSystem::midiSystem();
    m_monitor->attachTo(midi->integrator());
    m_preview->m_cachedGenerator = midi->generator();
    m_preview->m_cachedAmplitude = midi->amplitudeDecibel();
    m_preview->m_cachedAttackMsec = midi->attackMsec();
    m_preview->m_cachedDecayMsec = midi->decayMsec();
    m_preview->m_cachedDecayRatio = midi->decayRatio();
    m_preview->m_cachedReleaseMsec = midi->releaseMsec();
    m_preview->initializePreview();
    connect(m_preview, &SettingPageSynthHelper::previewConfigChanged, this, &MidiPage::syncPreview);
    connect(m_monitor, &MidiInputNoteMonitor::notePressed, this, &MidiPage::noteStarted);
    connect(m_monitor, &MidiInputNoteMonitor::noteReleased, this, &MidiPage::noteReleased);
    connect(m_monitor, &MidiInputNoteMonitor::allNotesReleased, this, &MidiPage::allNotesReleased);
    const auto portsChanged = [this] {
        emit labelsChanged();
        emit valuesChanged();
    };
    connect(midi, &MidiSystem::devicesChanged, this, portsChanged);
    connect(midi, &MidiSystem::deviceChanged, this, portsChanged);
}

MidiPage::~MidiPage() {
    if (!finish()) {
        auto *midi = AudioSystem::midiSystem();
        midi->applySynthesizerConfig(midi->generator(), midi->amplitudeDecibel(),
                                     midi->attackMsec(), midi->decayMsec(), midi->decayRatio(),
                                     midi->releaseMsec());
    }
}

void MidiPage::syncPreview() {
    AudioSystem::midiSystem()->applySynthesizerConfig(
        m_preview->m_cachedGenerator, m_preview->m_cachedAmplitude, m_preview->m_cachedAttackMsec,
        m_preview->m_cachedDecayMsec, m_preview->m_cachedDecayRatio,
        m_preview->m_cachedReleaseMsec);
    emit valuesChanged();
}

QVariantMap MidiPage::values() const {
    const auto *midi = AudioSystem::midiSystem();
    const auto device = midi->isDeviceReady() && midi->ports().ids().contains(midi->deviceId())
                            ? QVariant(midi->deviceId())
                            : QVariant{};
    return {
        {"device",      device                                     },
        {"deviceError", midi->deviceErrorString()                  },
        {"generator",   m_preview->m_cachedGenerator               },
        {"amplitude",   m_preview->m_cachedAmplitude               },
        {"attack",      m_preview->m_cachedAttackMsec              },
        {"decay",       m_preview->m_cachedDecayMsec               },
        {"sustain",     qRound(m_preview->m_cachedDecayRatio * 100)},
        {"release",     m_preview->m_cachedReleaseMsec             }
    };
}

QVariantMap MidiPage::choices() const {
    const auto *midi = AudioSystem::midiSystem();
    const auto names = midi->ports().names();
    const auto ids = midi->ports().ids();
    QHash<QString, int> occurrences;
    QVariantList devices;
    for (qsizetype i = 0; i < names.size(); ++i) {
        const auto &name = names.at(i);
        const int occurrence = ++occurrences[name];
        devices.append(
            choice(names.count(name) > 1 ? tr("%1 (Port %2)").arg(name).arg(occurrence) : name,
                   ids.at(i)));
    }
    if (!midi->isDeviceReady() || !ids.contains(midi->deviceId())) {
        const auto name = MidiPortList::nameOf(midi->deviceId());
        devices.append(
            choice(name.isEmpty() ? tr("(Not working)") : tr("%1 (Not working)").arg(name), {}));
    }
    return {
        {"device", devices}
    };
}

bool MidiPage::commit(const QString &key, const QVariant &value) {
    if (key == QStringLiteral("device")) {
        const auto id = value.toString();
        if (id.isEmpty())
            return false;
        if (!AudioSystem::midiSystem()->setDeviceId(id)) {
            emit labelsChanged();
            emit valuesChanged();
            emit writeFailed(QCoreApplication::translate("AppOptionsDialog", "MIDI"),
                             tr("Cannot open MIDI device %1").arg(MidiPortList::nameOf(id)), true);
            return false;
        }
    } else {
        preview(key, value.toDouble());
    }
    return true;
}

void MidiPage::preview(const QString &key, double value) {
    if (key == QStringLiteral("generator"))
        m_preview->m_cachedGenerator = qBound(0, qRound(value), 3);
    else if (key == QStringLiteral("amplitude"))
        m_preview->m_cachedAmplitude = qBound(-96., value, 0.);
    else if (key == QStringLiteral("attack"))
        m_preview->m_cachedAttackMsec = qBound(0, qRound(value), EnvelopeCurveView::kMaxAttackMsec);
    else if (key == QStringLiteral("decay"))
        m_preview->m_cachedDecayMsec = qBound(0, qRound(value), EnvelopeCurveView::kMaxDecayMsec);
    else if (key == QStringLiteral("sustain"))
        m_preview->m_cachedDecayRatio = qBound(0, qRound(value), 100) / 100.;
    else if (key == QStringLiteral("release"))
        m_preview->m_cachedReleaseMsec =
            qBound(0, qRound(value), EnvelopeCurveView::kMaxReleaseMsec);
    else
        return;
    m_dirty = true;
    m_preview->updatePreviewParameters();
}

void MidiPage::resetSynthesizer() {
    using Defaults = AudioSettings::MidiSynthesizerDefaults;
    m_preview->m_cachedGenerator = Defaults::Generator;
    m_preview->m_cachedAmplitude = Defaults::Amplitude;
    m_preview->m_cachedAttackMsec = Defaults::AttackMsec;
    m_preview->m_cachedDecayMsec = Defaults::DecayMsec;
    m_preview->m_cachedDecayRatio = Defaults::DecayRatio;
    m_preview->m_cachedReleaseMsec = Defaults::ReleaseMsec;
    m_dirty = true;
    m_preview->updatePreviewParameters();
}

bool MidiPage::finish() {
    if (!m_dirty)
        return true;
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return fail(QCoreApplication::translate("AppOptionsDialog", "Settings are unavailable."));
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return fail(snapshot.getError().message);
    auto audio = snapshot.get().audio;
    audio.midiSynthesizerGenerator = m_preview->m_cachedGenerator;
    audio.midiSynthesizerAmplitude = m_preview->m_cachedAmplitude;
    audio.midiSynthesizerAttackMilliseconds = m_preview->m_cachedAttackMsec;
    audio.midiSynthesizerDecayMilliseconds = m_preview->m_cachedDecayMsec;
    audio.midiSynthesizerDecayRatio = m_preview->m_cachedDecayRatio;
    audio.midiSynthesizerReleaseMilliseconds = m_preview->m_cachedReleaseMsec;
    const auto result = runtime->settings().updateAudio({}, audio);
    if (!result)
        return fail(result.getError().message);
    m_dirty = false;
    return true;
}

void MidiPage::attachKeyboard(QQuickItem *slot) {
    auto *keys = new HorizontalPianoKeyboardItem(slot);
    keys->setObjectName(QStringLiteral("midiPreviewKeyboard"));
    keys->setAcceptTouchEvents(true);
    keys->setKeepTouchGrab(true);
    keys->setSize(QSizeF(keys->implicitWidth(), keys->implicitHeight()));
    slot->setImplicitWidth(keys->width());
    slot->setImplicitHeight(keys->height());
    auto *theme = ThemeManager::instance();
    const auto refresh = [this, keys, theme] {
        keys->setWhiteKeyColor(theme->semanticColor(QStringLiteral("piano.key.white")));
        keys->setBlackKeyColor(theme->semanticColor(QStringLiteral("piano.key.black")));
        keys->setDividerColor(theme->semanticColor(QStringLiteral("piano.key.divider")));
        keys->setHighlightColor(AppColorPalette::instance()->keyHighlight(0));
        keys->setKeyboardFont(m_host->font());
    };
    refresh();
    if (auto *host = qobject_cast<AppOptionsDialog *>(m_host))
        connect(host, &AppOptionsDialog::appearanceChanged, keys, refresh);
    connect(keys, &PianoKeyboardItem::noteOn, this, [this](int key) {
        m_preview->noteOn(key);
        emit noteStarted(key);
    });
    connect(keys, &PianoKeyboardItem::noteOff, this, [this](int key) {
        m_preview->noteOff(key);
        emit noteReleased(key);
    });
    connect(m_monitor, &MidiInputNoteMonitor::notePressed, keys,
            [keys](int key) { keys->setHeldKey(key, true); });
    connect(m_monitor, &MidiInputNoteMonitor::noteReleased, keys,
            [keys](int key) { keys->setHeldKey(key, false); });
    connect(m_monitor, &MidiInputNoteMonitor::allNotesReleased, keys,
            &PianoKeyboardItem::clearHeldKeys);
}
