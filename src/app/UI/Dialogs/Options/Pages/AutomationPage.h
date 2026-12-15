#pragma once

#include "../OptionPageModel.h"
#include "Bootstrap/StartupArguments.h"
#include <QHash>
#include <QSet>
#include <optional>

struct ToolPermission {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(bool intrinsic MEMBER intrinsic)
public:
    QString id;
    bool intrinsic = false;

    bool operator==(const ToolPermission &) const = default;
};

struct ToolPermissionGroup {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QList<ToolPermission> tools MEMBER tools)
    Q_PROPERTY(int editable MEMBER editable)
public:
    QString id;
    QString name;
    QList<ToolPermission> tools;
    int editable = 0;
};

class AutomationPage final : public OptionPageModel {
    Q_OBJECT
    Q_PROPERTY(QList<ToolPermissionGroup> groups READ groups NOTIFY labelsChanged)
public:
    explicit AutomationPage(AppOptionsDialog *host);
    void setCustomPermissionOperationIds(QStringList ids);
    OptionValues values() const override;
    OptionChoices choices() const override;
    QList<ToolPermissionGroup> groups() const;
    bool commit(Setting::Key key, const QVariant &value) override;
    Q_INVOKABLE bool setToolEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool setGroupEnabled(const QString &category, bool enabled);
    Q_INVOKABLE void trigger(Setting::Key key);
    Q_INVOKABLE QString connectionDescription() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QString settingDescription(const QString &description,
                               StartupArguments::ConfigSource source) const;
    QString categoryDisplayName(const QString &category) const;
    QString runtimeStateDescription(const QString &state) const;
    QString currentMcpEndpoint() const;
    StartupArguments::EffectiveAutomationConfig effective() const;
    bool persist(const AutomationOption &next);
    StartupArguments::AutomationOverrides m_overrides;
    QStringList m_operations;
    QStringList m_categoryOrder;
    QHash<QString, QStringList> m_categoryTools;
    QSet<QString> m_intrinsic;
    std::optional<QStringList> m_invalidRoots;
    QString m_rootsError;
};
