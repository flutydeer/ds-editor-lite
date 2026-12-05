#pragma once

#include "../OptionPageModel.h"

class AppearancePage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit AppearancePage(AppOptionsDialog *host);
    QVariantMap values() const override;
    QVariantMap choices() const override;
    int choiceWidth(const QString &key) const override;
    bool commit(const QString &key, const QVariant &value) override;

private:
    QStringList m_fontFamilies;
};
