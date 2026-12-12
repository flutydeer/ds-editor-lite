#pragma once

#include <lite/PackageManager/Models/PackageInfo.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include "UI/Utils/QuickMenu.h"

class SingerMenuActions : public QObject {
    Q_OBJECT

public:
    explicit SingerMenuActions(QObject *parent = nullptr);
    QString currentText() const;
    SingerInfo currentSinger() const;
    SpeakerInfo currentSpeaker() const;

    void setCurrentData(const SingerInfo &singer, const SpeakerInfo &speaker,
                        bool preferInherit = false);
    void setDisplayTextOverride(const QString &text);
    void clearDisplayTextOverride();
    void refreshPresets(const QString &currentId, const QString &manageText);
    bool isInheritSelected() const;
    void setShowInheritItem(bool show);

    QuickMenu *mainMenu() const;

    void setLoadingText(const QString &text);

    void setItems(const QList<PackageInfo> &packages);

signals:
    void presetSelected(const QString &presetId);
    void managePresetsRequested(const SingerInfo &singer);
    void currentDataChanged();
    void currentTextChanged(const QString &text);
    void itemsPopulated();
    void presentationChanged();

private:
    struct Choice {
        QString text;
        SingerInfo singer;
        SpeakerInfo speaker;
        QAction *action;
        bool inherit;
    };
    struct Group {
        SingerInfo singer;
        QuickMenu *menu;
        QList<QAction *> presets;
    };
    void clear();
    void selectChoice(QAction *action);
    void addChoice(QuickMenu &menu, const QString &text, const SingerInfo &singer,
                   const SpeakerInfo &speaker, bool inherit = false);
    void updateDisplayText();
    void updateActionCheckStates() const;

    QuickMenu *const m_mainMenu;
    QList<Choice> m_choices;
    QList<Group> m_groups;
    Choice m_currentItem{};
    bool m_showInheritItem = false;
    bool m_inheritWasSelected = false;
    QAction *m_checkedPreset = nullptr;
    bool m_suppressCurrentActionCheck = false;
    QString m_loadingText;
    QString m_displayTextOverride;
};
