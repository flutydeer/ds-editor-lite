#pragma once

#include <QFont>
#include <QSize>
#include <QString>

struct DialogLabel {
    Q_GADGET
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(QFont font MEMBER font)
    Q_PROPERTY(bool rich READ isRich)
    Q_PROPERTY(int alignment READ alignment)

public:
    QString text;
    QFont font;
    bool isRich() const;
    int alignment() const { return text.isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft; }
    QSize size(int width = -1) const;
};

struct DialogSummary {
    Q_GADGET
    Q_PROPERTY(DialogLabel heading READ headingLabel)
    Q_PROPERTY(DialogLabel description READ descriptionLabel)

public:
    QString heading;
    QString description;
    DialogLabel headingLabel() const;
    DialogLabel descriptionLabel() const;
    int preferredWidth() const;
    int heightForWidth(int width, bool keepPreferredHeight = false) const;
    bool isEmpty() const { return heading.isEmpty() && description.isEmpty(); }
};
