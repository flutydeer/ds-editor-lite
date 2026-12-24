#pragma once

#include "../OptionPageModel.h"

class EditorPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit EditorPage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
};
