#pragma once

#include "../OptionPageModel.h"
#include <optional>

class AppearancePage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit AppearancePage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionValues choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;

private:
    bool graphicsBackendLocked() const;
    QStringList m_fontFamilies;
    std::optional<AppOptionsGlobal::GraphicsBackend> m_commandLineBackend;
};
