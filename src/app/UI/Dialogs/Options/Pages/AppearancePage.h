#pragma once

#include "../OptionPageModel.h"

class AppearancePage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit AppearancePage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionValues choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;

private:
    QStringList m_fontFamilies;
};
