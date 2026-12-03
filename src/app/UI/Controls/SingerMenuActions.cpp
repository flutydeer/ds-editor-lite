#include "SingerMenuActions.h"
#include "Utils/UiLanguageManager.h"

#include <QCoreApplication>
#include <utility>

SingerMenuActions::SingerMenuActions(QWidget *menuOwner, QObject *parent)
    : QObject(parent), m_mainMenu(new Menu(menuOwner)) {
}

SingerMenuActions::~SingerMenuActions() {
    delete m_mainMenu.data();
}

void SingerMenuActions::addGroup(const QString &groupName) const {
    const auto groupMenu = new Menu(groupName, m_mainMenu);
    m_mainMenu->addMenu(groupMenu);
}

void SingerMenuActions::addItem(const QString &itemText, const SingerInfo &singer,
                               const SpeakerInfo &spk) {
    addItemInternal(itemText, singer, spk, m_mainMenu);
}

void SingerMenuActions::addItemToGroup(const QString &groupName, const QString &itemText,
                                      const SingerInfo &singer, const SpeakerInfo &spk) {
    Menu *targetMenu = createGroupMenu(groupName);
    if (!targetMenu)
        return;

    if (targetMenu->menuAction()->property(m_singerIdentifierPropertyName.toUtf8()).isNull())
        targetMenu->menuAction()->setProperty(m_singerIdentifierPropertyName.toUtf8(),
                                              QVariant::fromValue(singer.identifier()));
    addItemInternal(itemText, singer, spk, targetMenu);
}

void SingerMenuActions::addItemInternal(const QString &itemText, const SingerInfo &singer,
                                       const SpeakerInfo &spk, QMenu *parentMenu) {
    auto action = new QAction(itemText, this);
    action->setCheckable(true);

    ComboBoxItemData itemData;
    itemData.text = itemText;
    itemData.singer = singer;
    itemData.speaker = spk;
    itemData.action = action;

    const QVariant variant = QVariant::fromValue(itemData);
    action->setProperty(m_propertyName.toUtf8(), variant);

    m_itemDataList.append(itemData);

    parentMenu->addAction(action);

    connect(action, &QAction::triggered, this, [this, action] { this->onActionTriggered(action); });

    if (m_itemDataList.size() == 1) {
        m_currentItem = itemData;
        updateDisplayText();
    }
    updateActionCheckStates();
}

void SingerMenuActions::clear() {
    for (const auto &item : std::as_const(m_itemDataList))
        if (item.action)
            item.action->deleteLater();
    for (auto *group : m_mainMenu->findChildren<Menu *>(QString{}, Qt::FindDirectChildrenOnly))
        group->deleteLater();
    m_mainMenu->clear();
    m_itemDataList.clear();
    m_currentItem = ComboBoxItemData();
    m_checkedInjectedAction = nullptr;
    m_suppressCurrentActionCheck = false;
    m_displayTextOverride.clear();
    updateDisplayText();
}

void SingerMenuActions::setItems(const QList<PackageInfo> &packages) {
    const bool inheritWasSelected = m_inheritWasSelected;
    const SingerInfo prevSinger = inheritWasSelected ? SingerInfo() : m_currentItem.singer;
    const SpeakerInfo prevSpeaker = inheritWasSelected ? SpeakerInfo() : m_currentItem.speaker;

    clear();

    if (m_showInheritItem) {
        // "Follow Track" inherit item — singer/speaker populated later via setCurrentData
        const auto action = new QAction(QCoreApplication::translate("TwoLevelComboBox", "Follow Track"), this);
        ComboBoxItemData inheritData;
        inheritData.text = QCoreApplication::translate("TwoLevelComboBox", "Follow Track");
        inheritData.isInheritItem = true;
        inheritData.action = action;

        const QVariant variant = QVariant::fromValue(inheritData);
        action->setProperty(m_propertyName.toUtf8(), variant);
        m_mainMenu->addAction(action);
        m_itemDataList.append(inheritData);
        connect(action, &QAction::triggered, this, [this, action] { onActionTriggered(action); });

        m_mainMenu->addSeparator();
    }

    addItem(QCoreApplication::translate("TwoLevelComboBox", "(No singer)"), {}, {});
    for (const auto &package : std::as_const(packages)) {
        const auto singers = package.singers();
        for (const auto &singer : singers) {
            QString singerText = singer.displayName(UiLanguageManager::currentBcp47Candidates());
            if (singer.speakers().size() == 1) {
                const auto spk = singer.speakers().first();
                addItem(singerText, singer, spk);
                continue;
            }
            if (singer.speakers().isEmpty()) {
                addItem(singerText, singer, {});
                continue;
            }
            const auto groupMenu = createGroupMenu(singerText, singer.identifier());
            for (const auto &spk : singer.speakers())
                addItemInternal(spk.displayName(UiLanguageManager::currentBcp47Candidates()),
                                singer, spk, groupMenu);
        }
    }

    // Restore previous selection
    if (inheritWasSelected && m_showInheritItem) {
        // Re-select inhert item — caller will update singer/speaker via
        if (!m_itemDataList.isEmpty() && m_itemDataList.first().isInheritItem) {
            m_currentItem = m_itemDataList.first();
        }
        m_inheritWasSelected = true;
    } else if (!prevSinger.isEmpty() || !prevSpeaker.isEmpty()) {
        setCurrentData(prevSinger, prevSpeaker);
    }

    // If nothing was selected, default to first item
    if (m_currentItem.text.isEmpty() && m_currentItem.singer.isEmpty() &&
        !m_currentItem.isInheritItem) {
        if (!m_itemDataList.isEmpty()) {
            m_currentItem = m_itemDataList.first();
        }
    }
    m_loadingText.clear();
    updateDisplayText();
    updateActionCheckStates();
    emit itemsPopulated();
}

QString SingerMenuActions::currentText() const {
    if (!m_loadingText.isEmpty())
        return m_loadingText;
    if (!m_displayTextOverride.isEmpty()) {
        if (m_currentItem.isInheritItem)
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
    if (m_currentItem.isInheritItem && effectiveText != m_currentItem.text) {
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
    m_checkedInjectedAction = nullptr;
    m_suppressCurrentActionCheck = false;
    if (preferInherit && m_showInheritItem) {
        // Find the inherit item and update its display singer/speaker
        for (auto &itemData : m_itemDataList) {
            if (itemData.isInheritItem) {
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
    for (const auto &itemData : m_itemDataList) {
        if (itemData.isInheritItem)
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

void SingerMenuActions::setCheckedInjectedAction(QAction *action) {
    m_checkedInjectedAction = action;
    updateActionCheckStates();
}

bool SingerMenuActions::isInheritSelected() const {
    return m_currentItem.isInheritItem;
}

void SingerMenuActions::setShowInheritItem(const bool show) {
    m_showInheritItem = show;
}

void SingerMenuActions::onActionTriggered(const QAction *action) {
    const QVariant variant = action->property(m_propertyName.toUtf8());
    if (variant.canConvert<ComboBoxItemData>()) {
        const auto itemData = variant.value<ComboBoxItemData>();

        if (!itemData.isInheritItem) {
            // When selecting a concrete singer, emit with the selected singer/speaker data
            m_inheritWasSelected = false;
        }
        m_currentItem = itemData;
        m_displayTextOverride.clear();
        m_checkedInjectedAction = nullptr;
        m_suppressCurrentActionCheck = false;
        updateDisplayText();
        updateActionCheckStates();

        emit currentDataChanged();
        emit currentTextChanged(m_currentItem.text);
    }
}

void SingerMenuActions::updateDisplayText() {
    emit presentationChanged();
}

void SingerMenuActions::updateActionCheckStates() const {
    for (const auto &itemData : m_itemDataList) {
        if (!itemData.action)
            continue;
        itemData.action->setCheckable(true);
        itemData.action->setChecked(!m_suppressCurrentActionCheck && !m_checkedInjectedAction &&
                                    itemData.action == m_currentItem.action);
    }

    for (const auto action : m_mainMenu->actions()) {
        if (!action->menu())
            continue;
        for (const auto menuAction : action->menu()->actions()) {
            if (!menuAction->property(m_injectedPropertyName.toUtf8()).toBool())
                continue;
            menuAction->setCheckable(true);
            menuAction->setChecked(menuAction == m_checkedInjectedAction);
        }
    }
}

void SingerMenuActions::setLoadingText(const QString &text) {
    m_loadingText = text;
    updateDisplayText();
}

Menu *SingerMenuActions::mainMenu() const {
    return m_mainMenu;
}

Menu *SingerMenuActions::groupMenuForSinger(const SingerInfo &singer) const {
    const auto identifier = singer.identifier();
    for (const auto action : m_mainMenu->actions()) {
        if (!action->menu())
            continue;
        const auto variant = action->property(m_singerIdentifierPropertyName.toUtf8());
        if (variant.canConvert<SingerIdentifier>() &&
            variant.value<SingerIdentifier>() == identifier) {
            return qobject_cast<Menu *>(action->menu());
        }
    }
    return nullptr;
}

void SingerMenuActions::clearInjectedActions() const {
    const_cast<SingerMenuActions *>(this)->m_checkedInjectedAction = nullptr;
    const auto actions = m_mainMenu->actions();
    for (const auto action : actions) {
        if (!action->menu())
            continue;
        const auto menuActions = action->menu()->actions();
        for (const auto menuAction : menuActions) {
            if (menuAction->property(m_injectedPropertyName.toUtf8()).toBool()) {
                action->menu()->removeAction(menuAction);
                menuAction->deleteLater();
            }
        }
    }
}

QAction *SingerMenuActions::addInjectedActionToSinger(const SingerInfo &singer,
                                                     const QString &text) const {
    const auto groupMenu = groupMenuForSinger(singer);
    if (!groupMenu)
        return nullptr;

    const auto action = new QAction(text, const_cast<SingerMenuActions *>(this));
    action->setCheckable(true);
    action->setProperty(m_injectedPropertyName.toUtf8(), true);
    groupMenu->addAction(action);
    updateActionCheckStates();
    return action;
}

QAction *SingerMenuActions::addInjectedSeparatorToSinger(const SingerInfo &singer) const {
    const auto groupMenu = groupMenuForSinger(singer);
    if (!groupMenu)
        return nullptr;

    const auto action = groupMenu->addSeparator();
    action->setProperty(m_injectedPropertyName.toUtf8(), true);
    return action;
}

Menu *SingerMenuActions::createGroupMenu(const QString &groupName) const {
    return createGroupMenu(groupName, {});
}

Menu *SingerMenuActions::createGroupMenu(const QString &groupName,
                                        const SingerIdentifier &identifier) const {
    QList<QAction *> actions = m_mainMenu->actions();
    for (const QAction *action : actions) {
        if (!action->menu())
            continue;
        const auto variant = action->property(m_singerIdentifierPropertyName.toUtf8());
        if (!identifier.isEmpty() && variant.canConvert<SingerIdentifier>() &&
            variant.value<SingerIdentifier>() == identifier) {
            return qobject_cast<Menu *>(action->menu());
        }
        if (identifier.isEmpty() && action->text() == groupName) {
            return qobject_cast<Menu *>(action->menu());
        }
    }
    const auto groupMenu = new Menu(groupName, m_mainMenu);
    m_mainMenu->addMenu(groupMenu);
    if (!identifier.isEmpty())
        groupMenu->menuAction()->setProperty(m_singerIdentifierPropertyName.toUtf8(),
                                             QVariant::fromValue(identifier));
    return groupMenu;
}
