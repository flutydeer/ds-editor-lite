#pragma once

#include "../OptionPageModel.h"
#include <QStandardItemModel>

class DeveloperPage final : public OptionPageModel {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *engineState READ engineState CONSTANT)
    Q_PROPERTY(int keyColumnWidth READ keyColumnWidth NOTIFY labelsChanged)
public:
    explicit DeveloperPage(AppOptionsDialog *host);
    OptionValues values() const override;
    OptionChoices choices() const override;
    bool commit(Setting::Key key, const QVariant &value) override;
    Q_INVOKABLE void trigger(Setting::Key key);

    QAbstractItemModel *engineState() const {
        return m_state;
    }

    int keyColumnWidth() const;

private:
    void refreshEngineState();
    QStandardItemModel *const m_state;
};
