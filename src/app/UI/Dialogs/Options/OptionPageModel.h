#pragma once

#include "Global/AppOptionsGlobal.h"
#include "Global/SettingKey.h"
#include <QFont>
#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <QUrl>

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

class OptionPageModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(OptionValues values READ values NOTIFY valuesChanged)
    Q_PROPERTY(OptionValues choices READ choices NOTIFY labelsChanged)
public:
    using Key = Setting::Key;
    OptionPageModel(AppOptionsDialog *host, AppOptionsGlobal::Option option);
    virtual OptionValues values() const = 0;

    virtual bool finish() {
        return true;
    }

    virtual OptionValues choices() const {
        return {};
    }

    Q_INVOKABLE int choiceWidth(Setting::Key key, const QVariantList &entries,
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
    static QVariantMap choice(const QString &text, const QVariant &value);
    bool fail(const QString &message);
    AppOptionsDialog *const m_host;
};
