#ifndef TWOLEVELCOMBOBOX_H
#define TWOLEVELCOMBOBOX_H

#include "UI/Controls/SingerMenuActions.h"

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Controls/WheelEventPolicy.h>
#include <QToolButton>

class QAction;

class TwoLevelComboBox : public QToolButton, public WheelEventPolicySupport {
    Q_OBJECT

public:
    explicit TwoLevelComboBox(QWidget *parent = nullptr);
    ~TwoLevelComboBox() override;

    SingerMenuActions *commands() const { return m_actions; }
    QString currentText() const;
    SingerInfo currentSinger() const;
    SpeakerInfo currentSpeaker() const;

    void setCurrentData(const SingerInfo &singer, const SpeakerInfo &speaker,
                        bool preferInherit = false);
    void setDisplayTextOverride(const QString &text);
    void clearDisplayTextOverride();
    void setCheckedInjectedAction(QAction *action);
    bool isInheritSelected() const;
    void setShowInheritItem(bool show);

    void addItem(const QString &itemText, const SingerInfo &singer, const SpeakerInfo &spk);

    void addGroup(const QString &groupName) const;
    void addItemToGroup(const QString &groupName, const QString &itemText, const SingerInfo &singer,
                        const SpeakerInfo &spk);

    Menu *mainMenu() const;
    Menu *groupMenuForSinger(const SingerInfo &singer) const;
    void clearInjectedActions() const;
    QAction *addInjectedActionToSinger(const SingerInfo &singer, const QString &text) const;
    QAction *addInjectedSeparatorToSinger(const SingerInfo &singer) const;

    void clear();

    void setLoadingText(const QString &text);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

public slots:
    void setItems(const QList<PackageInfo> &packages);

signals:
    void currentDataChanged();
    void currentTextChanged(const QString &text);
    void itemsPopulated();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void rebuildMenu() const;
    SingerMenuActions *m_actions;
    Menu *m_menu;
};

#endif // TWOLEVELCOMBOBOX_H
