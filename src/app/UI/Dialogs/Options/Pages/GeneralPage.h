#pragma once

#include "../OptionPageModel.h"
#include <QUrl>

class GeneralPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit GeneralPage(QWidget *host);
    QVariantMap values() const override;
    QVariantMap choices() const override;
    int choiceWidth(const QString &key) const override;
    bool commit(const QString &key, const QVariant &value) override;
    Q_INVOKABLE void browse(const QString &key);
    Q_INVOKABLE QStringList droppedPaths(const QString &key, const QList<QUrl> &urls) const;
};
