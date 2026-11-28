#ifndef OPTIONSCARDITEM_H
#define OPTIONSCARDITEM_H

#include <QWidget>

class QHBoxLayout;
class QVBoxLayout;
class QCheckBox;
class QLabel;

class OptionsCardItem : public QWidget {
    Q_OBJECT
public:
    explicit OptionsCardItem(QWidget *parent = nullptr);

    void setTitle(const QString &title) const;
    void setDescription(const QString &desc) const;
    void setTextAreaAlignment(Qt::Alignment alignment) const;
    void addWidget(QWidget *widget) const;
    // Leaves at least minimumWidth between the text and the controls, so a long
    // title is not squeezed and the gap grows with the row.
    void setControlGap(int minimumWidth) const;
    // expand = true lets the control take the rest of the row instead of only
    // its own size hint, for controls that need the card width (text fields,
    // lists). The title column then keeps its own width.
    void addWidget(QWidget *widget, bool expand) const;
    void removeWidget(QWidget *widget) const;

private:
    QHBoxLayout *m_mainLayout;
    QVBoxLayout *m_textLayout;
    QLabel *m_lbTitle;
    QLabel *m_lbDesc;
};

#endif // OPTIONSCARDITEM_H
