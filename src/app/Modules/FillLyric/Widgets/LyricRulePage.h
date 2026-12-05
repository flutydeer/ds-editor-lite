#pragma once
#include <QObject>
#include <QStringList>
#include <QVariantMap>

class QWindow;

namespace FillLyric {
    class LyricRulePage : public QObject {
        Q_OBJECT
        Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    public:
        explicit LyricRulePage(QWindow *owner);
        QVariantMap colors() const;
    signals:
        void colorsChanged();

    protected:
        void showWarning(const QString &title, const QString &message);
        static QStringList ruleLines(const QString &text);
    };
}
