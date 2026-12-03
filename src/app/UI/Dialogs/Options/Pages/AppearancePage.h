#pragma once

#include <QObject>
#include <QVariantMap>

class QWidget;

class AppearancePage final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY labelsChanged)
public:
    explicit AppearancePage(QWidget *host);
    QVariantMap values() const;
    QVariantMap choices() const;
    Q_INVOKABLE int choiceWidth(const QString &key) const;
    Q_INVOKABLE bool commit(const QString &key, const QVariant &value);

signals:
    void valuesChanged();
    void labelsChanged();
    void writeFailed(const QString &title, const QString &message, bool modal);

private:
    QWidget *m_host;
    QStringList m_fontFamilies;
};
