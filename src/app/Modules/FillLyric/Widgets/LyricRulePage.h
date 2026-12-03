#pragma once
#include <QQuickWidget>
#include <QStringList>
#include <QVariantMap>

namespace FillLyric {
    class LyricRulePage : public QQuickWidget {
        Q_OBJECT
        Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    public:
        explicit LyricRulePage(QWidget *parent = nullptr);
        QVariantMap colors() const;
    signals:
        void colorsChanged();

    protected:
        void loadPage(const QString &source, QVariantMap properties = {});
        void showWarning(const QString &title, const QString &message);
        static QStringList ruleLines(const QString &text);
    };
}
