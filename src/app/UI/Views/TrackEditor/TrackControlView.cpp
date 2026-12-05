#include "TrackControlView.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Controls/SingerMenuActions.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/SpeakerMixDisplayUtils.h"
#include "UI/Utils/QuickMenuActions.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include "Utils/LanguageDisplayUtils.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/Support/ObjectContext.h>

#include <QAction>
#include <QQuickItem>
#include <QWindow>
#include <utility>
#include <optional>

using SpeakerMixModel::SpeakerMixData;

namespace {
    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::TrustedGui};
    }
}

TrackControlView::TrackControlView(Track *track, QQuickItem *owner, QObject *parent)
    : QObject(parent), ITrack(track->id()), m_track(track), m_owner(owner),
      m_context(SingletonRegistry::current()), m_name(track->name()), m_control(track->control()) {
    ObjectContext::bind(this);
    connect(track, &Track::propertyChanged, this, [this, track] {
        m_name = track->name();
        m_control = track->control();
        emit presentationChanged();
    });
    ObjectContext::connect(track, &Track::voiceContextChanged, this,
                           [this] { refreshSingerComboPresentation(); });
    ObjectContext::connect(packageManager, &PackageManager::packagesRefreshed, this, [this] {
        if (m_singers)
            m_singers->setItems(packageManager->installedPackages().successfulPackages);
        refreshSingerComboPresentation();
    });
    ObjectContext::connect(appStatus, &AppStatus::moduleStatusChanged, this,
                           [this](AppStatus::ModuleType type, AppStatus::ModuleStatus) {
                               if (type == AppStatus::ModuleType::Package) {
                                   if (m_singers && singerAvailable())
                                       m_singers->setItems(
                                           packageManager->installedPackages().successfulPackages);
                                   refreshSingerComboPresentation();
                               }
                           });
    ObjectContext::connect(
        appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
            if (option == AppOptionsGlobal::General || option == AppOptionsGlobal::All)
                refreshSingerComboPresentation();
        });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TrackControlView::updateTrackColor);
}

Track *TrackControlView::track() const {
    return m_track;
}

QString TrackControlView::name() const {
    return m_name;
}

TrackControl TrackControlView::control() const {
    return m_control;
}

bool TrackControlView::muted() const {
    return m_control.mute();
}

bool TrackControlView::solo() const {
    return m_control.solo();
}

int TrackControlView::colorIndex() const {
    return m_track ? m_track->colorIndex() : 0;
}

void TrackControlView::setName(const QString &name) {
    if (m_name != name) {
        m_name = name;
        emit presentationChanged();
    }
}

void TrackControlView::setControl(const TrackControl &control) {
    m_control = control;
    emit presentationChanged();
}

void TrackControlView::rename(const QString &name) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_track || m_track->name() == name)
        return;
    Track::TrackProperties properties(*m_track);
    properties.name = name;
    trackController->changeTrackProperty(properties);
}

void TrackControlView::updateControl(const TrackControl &control) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_track)
        return;
    Track::TrackProperties properties(*m_track);
    properties.mute = control.mute();
    properties.solo = control.solo();
    trackController->changeTrackProperty(properties);
}

void TrackControlView::toggleMute() {
    auto next = m_control;
    next.setMute(!next.mute());
    updateControl(next);
}

void TrackControlView::toggleSolo() {
    auto next = m_control;
    next.setSolo(!next.solo());
    updateControl(next);
}

void TrackControlView::insertAfter() {
    const SingletonRegistry::Scope scope(m_context);
    if (m_track)
        emit insertNewTrackTriggered();
}

void TrackControlView::remove() {
    const SingletonRegistry::Scope scope(m_context);
    if (m_track)
        emit removeTrackTriggered(id());
}

QColor TrackControlView::indexColor() const {
    const SingletonRegistry::Scope scope(m_context);
    return AppColorPalette::instance()->trackHeaderColor(colorIndex());
}

QColor TrackControlView::indexTextColor() const {
    const SingletonRegistry::Scope scope(m_context);
    return AppColorPalette::instance()->clipForeground(colorIndex());
}

void TrackControlView::updateTrackColor() {
    emit presentationChanged();
}

void TrackControlView::setColorIndex(int index) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_track)
        trackController->changeTrackColor(m_track->id(), index);
}

void TrackControlView::previewColor(int index) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_track)
        return;
    if (m_colorBeforePreview < 0)
        m_colorBeforePreview = m_track->colorIndex();
    m_track->setColorIndex(index);
}

void TrackControlView::cancelColorPreview() {
    const SingletonRegistry::Scope scope(m_context);
    if (m_colorBeforePreview >= 0) {
        const auto original = std::exchange(m_colorBeforePreview, -1);
        if (m_track)
            m_track->setColorIndex(original);
    }
}

void TrackControlView::chooseColor(int index) {
    cancelColorPreview();
    setColorIndex(index);
}

LevelMeterViewModel *TrackControlView::levels() const {
    return m_levels;
}

void TrackControlView::setLevels(LevelMeterViewModel *model) {
    if (model != m_levels) {
        m_levels = model;
        emit levelsChanged();
    }
}

void TrackControlView::resetClipIndicator() {
    if (m_levels)
        m_levels->resetClip();
}

bool TrackControlView::singerAvailable() const {
    const SingletonRegistry::Scope scope(m_context);
    return m_track && appStatus->packageModuleStatus == AppStatus::ModuleStatus::Ready;
}

QString TrackControlView::singerLabel() const {
    const SingletonRegistry::Scope scope(m_context);
    if (!singerAvailable())
        return tr("(Scanning packages...)");
    if (m_singers)
        return m_singers->currentText();
    const auto &singer = m_track->singerInfo();
    const auto mix = SpeakerMixDisplayUtils::comboDisplayText(singer, m_track->speakerMixData());
    if (!mix.isEmpty())
        return mix;
    if (singer.isEmpty() || packageManager->findSingerByIdentifier(singer.identifier()).isEmpty())
        return QCoreApplication::translate("TwoLevelComboBox", "(No singer)");
    const auto languages = UiLanguageManager::currentBcp47Candidates();
    const auto label = singer.displayName(languages);
    const auto speaker = m_track->speakerInfo().displayName(languages);
    return speaker.isEmpty() ? label : label + QStringLiteral(" / ") + speaker;
}

SingerMenuActions *TrackControlView::singerActions() {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_singers) {
        m_singers = new SingerMenuActions(this);
        ObjectContext::connect(m_singers, &SingerMenuActions::currentTextChanged, this,
                               [this] { selectSinger(); });
        ObjectContext::connect(m_singers, &SingerMenuActions::itemsPopulated, this,
                               [this] { refreshSingerComboPresentation(); });
        if (singerAvailable())
            m_singers->setItems(packageManager->installedPackages().successfulPackages);
        else
            m_singers->setLoadingText(tr("(Scanning packages...)"));
    }
    return m_singers;
}

void TrackControlView::refreshSingerComboPresentation() {
    const SingletonRegistry::Scope scope(m_context);
    if (m_track && m_singers) {
        m_singers->setCurrentData(m_track->singerInfo(), m_track->speakerInfo());
        const auto text = SpeakerMixDisplayUtils::comboDisplayText(m_track->singerInfo(),
                                                                   m_track->speakerMixData());
        if (text.isEmpty())
            m_singers->clearDisplayTextOverride();
        else
            m_singers->setDisplayTextOverride(text);
        populatePresetMenus();
    }
    emit singerChanged();
    emit singerMenuInvalidated();
}

QVariantList TrackControlView::singerMenu() {
    return quickMenuActions(*singerActions()->mainMenu());
}

void TrackControlView::selectSinger() {
    const SingletonRegistry::Scope scope(m_context);
    const auto singerInfo = m_singers->currentSinger();
    const auto speakerInfo = m_singers->currentSpeaker();
    if (!m_track) {
        return;
    }
    if (m_track->singerInfo() == singerInfo && m_track->speakerInfo() == speakerInfo &&
        SpeakerMixModel::isSpeakerMixDataSingle(m_track->speakerMixData())) {
        return;
    }

    // The confirmation describes the current revision, so the command keeps
    // targeting it: a document change while the dialog is open fails instead
    // of clearing pronunciations the user never saw counted.
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    if (!runtime) {
        refreshSingerComboPresentation();
        return;
    }
    const auto context = commandContext(*runtime);
    const auto trackId = Automation::TrackId(m_track->id());
    confirmVoiceLanguageChange(singerInfo, [runtime, context, trackId, singerInfo, speakerInfo] {
        if (runtime)
            runtime->parameters().selectTrackSingleSpeaker(context, trackId, singerInfo,
                                                           speakerInfo);
    });
}

void TrackControlView::populatePresetMenus() {
    if (!m_singers)
        return;

    m_singers->clearInjectedActions();
    const auto sourcePreset = m_track ? SpeakerMixPresetStore::sourcePresetForData(
                                            m_track->singerInfo(), m_track->speakerMixData())
                                      : std::optional<SpeakerMixPreset>();
    QAction *checkedPresetAction = nullptr;
    const auto packages = packageManager->installedPackages().successfulPackages;
    for (const auto &package : packages) {
        for (const auto &singerInfo : package.singers()) {
            if (singerInfo.speakers().size() < 2 || !m_singers->groupMenuForSinger(singerInfo))
                continue;

            m_singers->addInjectedSeparatorToSinger(singerInfo);
            const auto presets = SpeakerMixPresetStore::presetsForSinger(singerInfo);
            for (const auto &preset : presets) {
                const auto action = m_singers->addInjectedActionToSinger(singerInfo, preset.name);
                if (!action)
                    continue;
                if (sourcePreset && preset.id == sourcePreset->id)
                    checkedPresetAction = action;
                connect(action, &QAction::triggered, this,
                        [this, presetId = preset.id] { onPresetApplied(presetId); });
            }

            m_singers->addInjectedSeparatorToSinger(singerInfo);
            if (const auto action =
                    m_singers->addInjectedActionToSinger(singerInfo, tr("Manage mix presets..."))) {
                connect(action, &QAction::triggered, this,
                        [this, singerInfo] { onManagePresetsAction(singerInfo); });
            }
        }
    }
    m_singers->setCheckedInjectedAction(checkedPresetAction);
}

void TrackControlView::onPresetApplied(const QString &presetId) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_track)
        return;

    const auto preset = SpeakerMixPresetStore::findPreset(presetId);
    if (!preset)
        return;
    const auto singerInfo = packageManager->findSingerByIdentifier(preset->singerIdentifier());
    if (singerInfo.isEmpty())
        return;

    const auto data = SpeakerMixPresetStore::speakerMixDataFromPreset(*preset, singerInfo);
    if (SpeakerMixModel::isSpeakerMixDataSingle(data)) {
        Toast::show(tr("Preset speakers are unavailable"));
        return;
    }
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    if (!runtime)
        return;
    const auto context = commandContext(*runtime);
    const auto trackId = Automation::TrackId(m_track->id());
    confirmVoiceLanguageChange(singerInfo, [runtime, context, trackId, singerInfo, data] {
        if (runtime)
            runtime->parameters().applyTrackSpeakerMix(context, trackId, singerInfo,
                                                       data.sources.first().speaker, data);
    });
}

QWindow *TrackControlView::presentationWindow() const {
    return EditorInputSurface(m_owner.data()).renderWindow();
}

void TrackControlView::closeWithTrackView(QObject &dialog) const {
    connect(this, &QObject::destroyed, &dialog, &QObject::deleteLater);
    connect(m_track.data(), &QObject::destroyed, &dialog, &QObject::deleteLater);
    connect(m_owner.data(), &QQuickItem::windowChanged, &dialog, &QObject::deleteLater);
}

void TrackControlView::confirmVoiceLanguageChange(const SingerInfo &targetSinger,
                                                  std::function<void()> apply) {
    auto *owner = presentationWindow();
    if (!m_track || !owner) {
        refreshSingerComboPresentation();
        return;
    }

    // Only clips that follow the track move with it, so the confirmation covers
    // exactly the notes the cascade can touch.
    QList<Note *> notes;
    for (const auto clip : m_track->clips()) {
        if (!clip || clip->clipType() != IClip::Singing)
            continue;
        const auto *singing = static_cast<SingingClip *>(clip);
        if (!singing->usesTrackVoiceContext())
            continue;
        for (const auto note : singing->notes())
            notes.append(note);
    }
    const auto impact = LanguageCompatibility::repairImpact(notes, targetSinger);
    if (impact.isEmpty()) {
        apply();
        refreshSingerComboPresentation();
        return;
    }

    QStringList lines;
    if (impact.conflictedNotes > 0) {
        QStringList conflictLanguages;
        for (const auto &language : impact.conflictLanguages)
            conflictLanguages.append(LanguageDisplayUtils::displayName(language));
        lines.append(tr("%L1 note(s) declare %2, which the new singer cannot convert.")
                         .arg(impact.conflictedNotes)
                         .arg(conflictLanguages.join(tr(", "))));
    }
    if (impact.clearedPronunciations > 0) {
        lines.append(tr("Switching clears the edited pronunciation of %L1 note(s).")
                         .arg(impact.clearedPronunciations));
    }

    auto *dialog = new MessageDialog(tr("Change Singer"), lines.join(u'\n'), owner);
    constexpr int continueButton = 1;
    dialog->setProjectModal();
    dialog->addButton(tr("Cancel"), 0, QDialogButtonBox::RejectRole);
    dialog->addAccentButton(tr("Continue"), continueButton, QDialogButtonBox::AcceptRole);
    closeWithTrackView(*dialog);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(dialog, &QObject::destroyed, this, &TrackControlView::refreshSingerComboPresentation);
    auto chosen = [this, owner = QPointer(owner), apply = std::move(apply)](int choice) {
        if (choice != continueButton || !m_track || !owner || owner != presentationWindow())
            return;
        const SingletonRegistry::Scope scope(m_context);
        apply();
    };
    connect(dialog, &MessageDialog::buttonChosen, this, std::move(chosen), Qt::SingleShotConnection);
    dialog->show();
    dialog->requestActivate();
}

void TrackControlView::onManagePresetsAction(const SingerInfo &singerInfo) {
    const SingletonRegistry::Scope scope(m_context);
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    auto *owner = presentationWindow();
    if (!m_track || !owner || !runtime || singerInfo.speakers().size() < 2)
        return;

    const auto context = commandContext(*runtime);
    const auto trackId = Automation::TrackId(m_track->id());
    const auto initialData = m_track->singerInfo().identifier() == singerInfo.identifier()
                                 ? m_track->speakerMixData()
                                 : SpeakerMixData();
    auto *dialog = new SpeakerMixDialog(singerInfo, initialData, owner);
    dialog->setProjectModal();
    closeWithTrackView(*dialog);
    auto finished = [this, dialog, owner = QPointer(owner), runtime, context, trackId,
                     singerInfo](int result) {
        const SingletonRegistry::Scope scope(m_context);
        if (result == QuickFormDialog::Accepted && m_track && owner &&
            owner == presentationWindow()) {
            const auto data = dialog->speakerMixData();
            if (!SpeakerMixModel::isSpeakerMixDataSingle(data)) {
                confirmVoiceLanguageChange(singerInfo, [runtime, context, trackId, singerInfo, data] {
                    if (runtime)
                        runtime->parameters().applyTrackSpeakerMix(
                            context, trackId, singerInfo, data.sources.first().speaker, data);
                });
                return;
            }
        }
        refreshSingerComboPresentation();
    };
    connect(dialog, &QuickFormDialog::finished, this, std::move(finished), Qt::SingleShotConnection);
    connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
    dialog->show();
    dialog->requestActivate();
}
