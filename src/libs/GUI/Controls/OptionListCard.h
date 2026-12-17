#ifndef OPTIONLISTCARD_H
#define OPTIONLISTCARD_H

#include <lite/GUI/Controls/OptionsCard.h>

#include <QHash>

class DividerLine;
class OptionsCardItem;
class QVBoxLayout;

class OptionListCard : public OptionsCard {
    Q_OBJECT

public:
    explicit OptionListCard(QWidget *parent = nullptr);
    explicit OptionListCard(QString title, QWidget *parent = nullptr);

    OptionsCardItem *addItem(OptionsCardItem *item);
    OptionsCardItem *addItem(const QString &title, QWidget *control);
    OptionsCardItem *addItem(const QString &title, QWidget *control, bool expand);
    OptionsCardItem *addItem(const QString &title, const QString &description);
    OptionsCardItem *addItem(const QString &title, const QList<QWidget *> &controls);
    OptionsCardItem *addItem(const QString &title, const QString &description, QWidget *control);
    OptionsCardItem *addItem(const QString &title, const QString &description,
                             const QList<QWidget *> &controls);
    // Appends a widget that has to span the whole card instead of sitting in the
    // title/control row, e.g. a title-less block such as a track list. Pass
    // separate = false to keep it attached to the row above.
    QWidget *addFullWidthItem(QWidget *widget, bool separate = true);
    void setItemVisible(QWidget *item, bool visible);

private:
    using OptionsCard::card;
    void initUi();
    void appendToCard(QWidget *widget, bool separate);
    QString m_title = "Card Title";
    QVBoxLayout *m_cardLayout = nullptr;
    QHash<QWidget *, DividerLine *> m_itemDividers;
    int m_itemCount = 0;
};



#endif // OPTIONLISTCARD_H
