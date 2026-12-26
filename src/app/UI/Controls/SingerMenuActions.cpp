#include "SingerMenuActions.h"
#include <algorithm>
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Utils/SpeakerMixDisplayUtils.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Controls/Toast.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/Support/ObjectContext.h>

#include <QAction>
#include <utility>

namespace {
    QString speakerLabel(const SingerInfo &singer, const SpeakerInfo &speaker) {
        const auto languages = UiLanguageManager::currentBcp47Candidates();
        const auto name = singer.displayName(languages);
        const auto voice = speaker.displayName(languages);
        return name.isEmpty() || voice.isEmpty() ? name : name + QStringLiteral(" / ") + voice;
    }
}

SingerMenuActions::SingerMenuActions(QObject *parent)
    : QObject(parent), m_mainMenu(new QuickMenu(this)) {
}

void SingerMenuActions::addChoice(QuickMenu &menu, const QString &text, const SingerInfo &singer,
                                  const SpeakerInfo &speaker, bool inherit) {
    auto *action = menu.addAction(text);
    action->setCheckable(true);
    m_choices.append(Choice{text, singer, speaker, action, inherit});
    connect(action, &QAction::triggered, this, [this, action] { selectChoice(action); });
}

void SingerMenuActions::clear() {
    m_choices.clear();
    m_groups.clear();
    m_currentItem = {};
    m_checkedChoice = nullptr;
    m_presetId.clear();
    m_displayTextOverride.clear();
    m_mainMenu->clear();
}

void SingerMenuActions::setItems(const QList<PackageInfo> &packages) {
    const bool inheritWasSelected = m_inheritWasSelected;
    const SingerInfo prevSinger = inheritWasSelected ? SingerInfo() : m_currentItem.singer;
    const SpeakerInfo prevSpeaker = inheritWasSelected ? SpeakerInfo() : m_currentItem.speaker;

    clear();

    if (m_showInheritItem) {
        addChoice(*m_mainMenu, tr("Follow Track"), {}, {}, true);
        m_mainMenu->addSeparator();
    }
    addChoice(*m_mainMenu, tr("(No singer)"), {}, {});
    const auto languages = UiLanguageManager::currentBcp47Candidates();
    for (const auto &package : std::as_const(packages)) {
        const auto singers = package.singers();
        for (const auto &singer : singers) {
            const auto singerText = singer.displayName(languages);
            const auto speakers = singer.speakers();
            if (speakers.size() <= 1) {
                addChoice(*m_mainMenu, singerText, singer, speakers.value(0));
                continue;
            }
            auto *menu = m_mainMenu->addMenu(singerText);
            const auto index = m_groups.size();
            m_groups.append(Group{singer, menu, {}, {}});
            for (const auto &spk : speakers)
                addChoice(*menu, spk.displayName(languages), singer, spk);
            ObjectContext::connect(menu, &QuickMenu::aboutToShow, this,
                                   [this, index] { refreshPresets(m_groups[index]); });
        }
    }
    m_currentItem = m_choices.first();
    if (inheritWasSelected && m_showInheritItem)
        m_inheritWasSelected = true;
    else if (!prevSinger.isEmpty() || !prevSpeaker.isEmpty())
        matchChoice(prevSinger, prevSpeaker, false);
    m_loadingText.clear();
    updateCheckedChoice();
    emit itemsPopulated();
}

QString SingerMenuActions::voiceLabel(const SingerInfo &singer, const SpeakerInfo &speaker,
                                     const SpeakerMixModel::SpeakerMixData &mix) {
    const auto label = SpeakerMixDisplayUtils::comboDisplayText(singer, mix);
    if (!label.isEmpty())
        return label;
    if (singer.isEmpty() || packageManager->findSingerByIdentifier(singer.identifier()).isEmpty())
        return tr("(No singer)");
    return speakerLabel(singer, speaker);
}

QString SingerMenuActions::currentText() const {
    if (!m_loadingText.isEmpty())
        return m_loadingText;
    const auto label = m_displayTextOverride.isEmpty()
                           ? speakerLabel(m_currentItem.singer, m_currentItem.speaker)
                           : m_displayTextOverride;
    if (label.isEmpty())
        return m_currentItem.text;
    return m_currentItem.inherit ? tr("Follow Track") + " (" + label + ")" : label;
}

SingerInfo SingerMenuActions::currentSinger() const {
    return m_currentItem.singer;
}

SpeakerInfo SingerMenuActions::currentSpeaker() const {
    return m_currentItem.speaker;
}

void SingerMenuActions::setCurrentVoice(const SingerInfo &singer, const SpeakerInfo &speaker,
                                       const SpeakerMixModel::SpeakerMixData &mix,
                                       bool preferInherit) {
    matchChoice(singer, speaker, preferInherit);
    m_displayTextOverride = SpeakerMixDisplayUtils::comboDisplayText(singer, mix);
    m_presetSinger = singer.identifier();
    m_presetId = mix.sourcePresetId;
    updateCheckedChoice();
}

void SingerMenuActions::matchChoice(const SingerInfo &singer, const SpeakerInfo &speaker,
                                   bool preferInherit) {
    if (preferInherit && m_showInheritItem) {
        // Find the inherit item and update its display singer/speaker
        for (auto &itemData : m_choices) {
            if (itemData.inherit) {
                itemData.singer = singer;
                itemData.speaker = speaker;
                m_currentItem = itemData;
                m_inheritWasSelected = true;
                return;
            }
        }
    }
    m_inheritWasSelected = false;
    for (const auto &itemData : m_choices) {
        if (itemData.inherit)
            continue;
        if (itemData.singer == singer && itemData.speaker == speaker) {
            m_currentItem = itemData;
            return;
        }
    }
}

bool SingerMenuActions::isInheritSelected() const {
    return m_currentItem.inherit;
}

void SingerMenuActions::setShowInheritItem(const bool show) {
    m_showInheritItem = show;
}

void SingerMenuActions::selectChoice(QAction *action) {
    const auto &choices = std::as_const(m_choices);
    const auto selected = std::ranges::find(choices, action, &Choice::action);
    if (selected == choices.end())
        return;
    m_currentItem = *selected;
    m_inheritWasSelected = selected->inherit;
    m_displayTextOverride.clear();
    m_presetId.clear();
    updateCheckedChoice();
    emit singerSelected();
}

void SingerMenuActions::updateCheckedChoice() {
    auto *checked = m_displayTextOverride.isEmpty() && m_presetId.isEmpty()
                        ? m_currentItem.action
                        : nullptr;
    if (m_checkedChoice && m_checkedChoice != checked)
        m_checkedChoice->setChecked(false);
    m_checkedChoice = checked;
    if (checked)
        checked->setChecked(true);
}

void SingerMenuActions::refreshPresets(Group &group) {
    const auto presets = SpeakerMixPresetStore::presetsForSinger(group.singer);
    QStringList ids;
    for (const auto &preset : presets)
        ids.append(preset.id);
    if (group.footer.isEmpty() || ids != group.presetIds) {
        for (auto *action : std::as_const(group.footer)) {
            group.menu->removeAction(action);
            action->deleteLater();
        }
        group.footer.clear();
        group.presetIds = ids;
        if (!presets.isEmpty())
            group.footer.append(group.menu->addSeparator());
        for (const auto &preset : presets) {
            auto *action = group.menu->addAction(preset.name);
            group.footer.append(action);
            action->setCheckable(true);
            ObjectContext::connect(action, &QAction::triggered, this,
                                   [this, id = preset.id] { selectPreset(id); });
        }
        group.footer.append(group.menu->addSeparator());
        auto *manage = group.menu->addAction(tr("Manage mix presets..."));
        group.footer.append(manage);
        connect(manage, &QAction::triggered, this, [this, singer = group.singer] {
            emit managePresetsRequested(singer);
        });
    }
    const bool currentSinger = m_presetSinger == group.singer.identifier();
    for (qsizetype i = 0; i < presets.size(); ++i) {
        auto *action = group.footer.at(i + 1); // The first row separates voices and presets.
        action->setText(presets[i].name);
        action->setChecked(currentSinger && m_presetId == presets[i].id);
    }
}

void SingerMenuActions::selectPreset(const QString &id) {
    const auto preset = SpeakerMixPresetStore::findPreset(id);
    if (!preset)
        return;
    const auto singer = packageManager->findSingerByIdentifier(preset->singerIdentifier());
    if (singer.isEmpty())
        return;
    const auto data = SpeakerMixPresetStore::speakerMixDataFromPreset(*preset, singer);
    if (SpeakerMixModel::isSpeakerMixDataSingle(data)) {
        Toast::show(tr("Preset speakers are unavailable"));
        return;
    }
    emit presetSelected(singer, data);
}

void SingerMenuActions::setLoadingText(const QString &text) {
    m_loadingText = text;
}

QList<QuickMenuEntry> SingerMenuActions::entries() const {
    return quickMenuActions(*m_mainMenu);
}
