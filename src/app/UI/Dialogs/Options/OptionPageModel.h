#pragma once

#include "Automation/SettingsAutomationFacade.h"
#include "Global/AppOptionsGlobal.h"
#include "Global/SettingKey.h"
#include <QFont>
#include <QHash>
#include <QObject>
#include <QVariant>
#include <QUrl>
#include <initializer_list>
#include <optional>
#include <utility>

class AppOptionsDialog;

class OptionValues {
    Q_GADGET

public:
    OptionValues() = default;
    OptionValues(std::initializer_list<std::pair<Setting::Key, QVariant>> values)
        : m_values(values) {}

    void insert(Setting::Key key, const QVariant &value) { m_values.insert(key, value); }
    Q_INVOKABLE QVariant get(Setting::Key key) const { return m_values.value(key); }

private:
    QHash<Setting::Key, QVariant> m_values;
};

struct OptionChoice {
    Q_GADGET
    Q_PROPERTY(QString text MEMBER text CONSTANT)
    Q_PROPERTY(QVariant value MEMBER value CONSTANT)
public:
    QString text;
    QVariant value;
};

using OptionChoiceList = QList<OptionChoice>;

class OptionChoices {
    Q_GADGET
public:
    OptionChoices() = default;

    OptionChoices(std::initializer_list<std::pair<Setting::Key, OptionChoiceList>> entries)
        : m_entries(entries) {
    }

    Q_INVOKABLE QList<OptionChoice> get(Setting::Key key) const {
        return m_entries.value(key);
    }

private:
    QHash<Setting::Key, OptionChoiceList> m_entries;
};

class OptionPageModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(OptionValues values READ values NOTIFY valuesChanged)
    Q_PROPERTY(OptionChoices choices READ choices NOTIFY labelsChanged)
public:
    using Key = Setting::Key;
    OptionPageModel(AppOptionsDialog *host, AppOptionsGlobal::Option option);
    OptionPageModel(AppOptionsDialog *host,
                    std::initializer_list<AppOptionsGlobal::Option> options);
    virtual OptionValues values() const = 0;

    virtual bool finish() {
        return true;
    }

    virtual OptionChoices choices() const {
        return {};
    }

    Q_INVOKABLE int choiceWidth(Setting::Key key, const QList<OptionChoice> &entries,
                                const QFont &font) const;
    Q_INVOKABLE double decibelsToSlider(double value) const;
    Q_INVOKABLE double sliderToDecibels(double value) const;
    Q_INVOKABLE double evaluateExpression(QString text) const;
    Q_INVOKABLE virtual void browse(Setting::Key key);
    Q_INVOKABLE virtual QStringList droppedPaths(Setting::Key key, const QList<QUrl> &urls) const;
    Q_INVOKABLE virtual bool commit(Setting::Key key, const QVariant &value) = 0;

signals:
    void valuesChanged();
    void labelsChanged();
    void writeFailed(const QString &title, const QString &message, bool modal);

protected:
    struct SettingsEdit {
        Automation::SettingsAutomationFacade &facade;
        Automation::SettingsSnapshotDto original;
    };

    static OptionChoice choice(const QString &text, const QVariant &value) {
        return {text, value};
    }

    Automation::SettingsAutomationFacade *settingsFacade();
    std::optional<SettingsEdit> readSettings();
    bool fail(const QString &message, const QString &modalTitle = {});
    AppOptionsDialog *const m_host;
    QList<AppOptionsGlobal::Option> m_options;
};
