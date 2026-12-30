#pragma once

#include "../OptionPageModel.h"
#include "Bootstrap/AppEnvironment.h"
#include <QVariantList>

class GeneralPage final : public OptionPageModel {
    Q_OBJECT
    Q_PROPERTY(QVariantList themePreviews READ themePreviews NOTIFY themePreviewsChanged)
public:
    GeneralPage(AppOptionsDialog *host, const AppEnvironment::GraphicsBackendOverrides &graphics);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
    QVariantList themePreviews() const;

signals:
    void themePreviewsChanged();

private:
    bool applyGeneral(Setting::Key key, const QVariant &value);
    bool applyAppearance(Setting::Key key, const QVariant &value);
    QStringList m_fontFamilies;
    const AppEnvironment::GraphicsBackendOverrides m_graphics;
};
