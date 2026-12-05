#pragma once

#include "Global/AppOptionsGlobal.h"
#include <QObject>
#include <QVariantMap>
#include <QUrl>

class AppOptionsDialog;

class OptionPageModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY labelsChanged)
public:
    OptionPageModel(AppOptionsDialog *host, AppOptionsGlobal::Option option);
    virtual QVariantMap values() const = 0;

    virtual bool finish() {
        return true;
    }

    virtual QVariantMap choices() const {
        return {};
    }

    Q_INVOKABLE virtual int choiceWidth(const QString &key) const;
    Q_INVOKABLE double decibelsToSlider(double value) const;
    Q_INVOKABLE double sliderToDecibels(double value) const;
    Q_INVOKABLE double evaluateExpression(QString text) const;
    Q_INVOKABLE virtual void browse(const QString &key);
    Q_INVOKABLE virtual QStringList droppedPaths(const QString &key, const QList<QUrl> &urls) const;
    Q_INVOKABLE virtual bool commit(const QString &key, const QVariant &value) = 0;

signals:
    void valuesChanged();
    void labelsChanged();
    void writeFailed(const QString &title, const QString &message, bool modal);

protected:
    static QVariantMap choice(const QString &text, const QVariant &value);
    bool fail(const QString &message);
    AppOptionsDialog *const m_host;
};
