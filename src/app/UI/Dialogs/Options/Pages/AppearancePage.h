#pragma once

#include "../OptionPageModel.h"
#include "Bootstrap/AppEnvironment.h"

class AppearancePage final : public OptionPageModel {
    Q_OBJECT
public:
    AppearancePage(AppOptionsDialog *host,
                   const AppEnvironment::GraphicsBackendOverrides &graphics);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;

private:
    QStringList m_fontFamilies;
    const AppEnvironment::GraphicsBackendOverrides m_graphics;
};
