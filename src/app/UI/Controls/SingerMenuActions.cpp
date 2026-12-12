#include "SingerMenuActions.h"
#include <algorithm>
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "Utils/UiLanguageManager.h"

#include <QCoreApplication>
#include <QAction>
#include <utility>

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
    m_checkedPreset = nullptr;
    m_suppressCurrentActionCheck = false;
    m_displayTextOverride.clear();
    m_mainMenu->clear();
}

void SingerMenuActions::setItems(const QList<PackageInfo> &packages) {
    const bool inheritWasSelected = m_inheritWasSelected;
    const SingerInfo prevSinger = inheritWasSelected ? SingerInfo() : m_currentItem.singer;
    const SpeakerInfo prevSpeaker = inheritWasSelected ? SpeakerInfo() : m_currentItem.speaker;

    clear();

    if (m_showInheritItem) {
        addChoice(*m_mainMenu, QCoreApplication::translate("TwoLevelComboBox", "Follow Track"),
                  {}, {}, true);
        m_mainMenu->addSeparator();
    }
    addChoice(*m_mainMenu, QCoreApplication::translate("TwoLevelComboBox", "(No singer)"), {}, {});
    for (const auto &package : std::as_const(packages)) {
        const auto singers = package.singers();
        for (const auto &singer : singers) {
            QString singerText = singer.displayName(UiLanguageManager::currentBcp47Candidates());
            if (singer.speakers().size() == 1) {
                const auto spk = singer.speakers().first();
                addChoice(*m_mainMenu, singerText, singer, spk);
                continue;
            }
            if (singer.speakers().isEmpty()) {
                addChoice(*m_mainMenu, singerText, singer, {});
                continue;
            }
            auto *menu = m_mainMenu->addMenu(singerText);
            m_groups.append(Group{singer, menu, {}});
            for (const auto &spk : singer.speakers())
                addChoice(*menu, spk.displayName(UiLanguageManager::currentBcp47Candidates()),
                          singer, spk);
        }
    }
    m_currentItem = m_choices.first();
    if (inheritWasSelected && m_showInheritItem)
        m_inheritWasSelected = true;
    else if (!prevSinger.isEmpty() || !prevSpeaker.isEmpty())
        setCurrentData(prevSinger, prevSpeaker);
    m_loadingText.clear();
    updateDisplayText();
    updateActionCheckStates();
    emit itemsPopulated();
}

QString SingerMenuActions::currentText() const {
    if (!m_loadingText.isEmpty())
        return m_loadingText;
    if (!m_displayTextOverride.isEmpty()) {
        if (m_currentItem.inherit)
            return QCoreApplication::translate("TwoLevelComboBox", "Follow Track") + " (" + m_displayTextOverride + ")";
        return m_displayTextOverride;
    }
    const QString singerName =
        m_currentItem.singer.displayName(UiLanguageManager::currentBcp47Candidates());
    const QString speakerName =
        m_currentItem.speaker.displayName(UiLanguageManager::currentBcp47Candidates());
    QString effectiveText;
    if (singerName.isEmpty()) {
        effectiveText = m_currentItem.text;
    } else if (speakerName.isEmpty()) {
        effectiveText = singerName;
    } else {
        effectiveText = singerName + " / " + speakerName;
    }
    if (m_currentItem.inherit && effectiveText != m_currentItem.text) {
        return QCoreApplication::translate("TwoLevelComboBox", "Follow Track") + " (" + effectiveText + ")";
    }
    return effectiveText;
}

SingerInfo SingerMenuActions::currentSinger() const {
    return m_currentItem.singer;
}

SpeakerInfo SingerMenuActions::currentSpeaker() const {
    return m_currentItem.speaker;
}

void SingerMenuActions::setCurrentData(const SingerInfo &singer, const SpeakerInfo &speaker,
                                      const bool preferInherit) {
    m_displayTextOverride.clear();
    m_checkedPreset = nullptr;
    m_suppressCurrentActionCheck = false;
    if (preferInherit && m_showInheritItem) {
        // Find the inherit item and update its display singer/speaker
        for (auto &itemData : m_choices) {
            if (itemData.inherit) {
                itemData.singer = singer;
                itemData.speaker = speaker;
                m_currentItem = itemData;
                m_inheritWasSelected = true;
                updateDisplayText();
                updateActionCheckStates();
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
            updateDisplayText();
            updateActionCheckStates();
            return;
        }
    }
}

void SingerMenuActions::setDisplayTextOverride(const QString &text) {
    m_displayTextOverride = text;
    m_suppressCurrentActionCheck = !text.isEmpty();
    updateDisplayText();
    updateActionCheckStates();
}

void SingerMenuActions::clearDisplayTextOverride() {
    m_displayTextOverride.clear();
    m_suppressCurrentActionCheck = false;
    updateDisplayText();
    updateActionCheckStates();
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
    m_checkedPreset = nullptr;
    m_suppressCurrentActionCheck = false;
    updateDisplayText();
    updateActionCheckStates();
    emit currentDataChanged();
    emit currentTextChanged(m_currentItem.text);
}

void SingerMenuActions::updateDisplayText() {
    emit presentationChanged();
}

void SingerMenuActions::updateActionCheckStates() const {
    for (const auto &itemData : m_choices) {
        if (!itemData.action)
            continue;
        itemData.action->setChecked(!m_suppressCurrentActionCheck && !m_checkedPreset &&
                                    itemData.action == m_currentItem.action);
    }

    for (const auto &group : m_groups)
        for (auto *action : group.presets)
            if (action->isCheckable())
                action->setChecked(action == m_checkedPreset);
}

void SingerMenuActions::refreshPresets(const QString &currentId, const QString &manageText) {
    m_checkedPreset = nullptr;
    for (auto &group : m_groups) {
        for (auto *action : std::as_const(group.presets)) {
            group.menu->removeAction(action);
            action->deleteLater();
        }
        group.presets.clear();
        const auto presets = SpeakerMixPresetStore::presetsForSinger(group.singer);
        if (!presets.isEmpty())
            group.presets.append(group.menu->addSeparator());
        for (const auto &preset : presets) {
            auto *action = group.menu->addAction(preset.name);
            group.presets.append(action);
            action->setCheckable(true);
            if (!currentId.isEmpty() && currentId == preset.id)
                m_checkedPreset = action;
            connect(action, &QAction::triggered, this, [this, id = preset.id] {
                emit presetSelected(id);
            });
        }
        group.presets.append(group.menu->addSeparator());
        auto *manage = group.menu->addAction(manageText);
        group.presets.append(manage);
        connect(manage, &QAction::triggered, this, [this, singer = group.singer] {
            emit managePresetsRequested(singer);
        });
    }
    updateActionCheckStates();
}

void SingerMenuActions::setLoadingText(const QString &text) {
    m_loadingText = text;
    updateDisplayText();
}

QuickMenu *SingerMenuActions::mainMenu() const {
    return m_mainMenu;
}
