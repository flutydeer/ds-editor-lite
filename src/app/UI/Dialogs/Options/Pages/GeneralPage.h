#pragma once

#include "../OptionPageModel.h"
#include <QUrl>

class GeneralPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit GeneralPage(AppOptionsDialog *host);
    QVariantMap values() const override;
    QVariantMap choices() const override;
    int choiceWidth(const QString &key) const override;
    bool commit(const QString &key, const QVariant &value) override;
    void browse(const QString &key) override;
    QStringList droppedPaths(const QString &key, const QList<QUrl> &urls) const override;

private:
    bool apply(const QString &key, const QVariant &value);
};
