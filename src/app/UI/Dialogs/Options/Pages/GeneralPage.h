#pragma once

#include "../OptionPageModel.h"
#include <QUrl>

class GeneralPage final : public OptionPageModel {
    Q_OBJECT
public:
    explicit GeneralPage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
    void browse(Setting::Key key) override;
    QStringList droppedPaths(Setting::Key key, const QList<QUrl> &urls) const override;

private:
    bool apply(Setting::Key key, const QVariant &value);
};
