#pragma once
#include <QObject>
#include <QStringList>

class QWindow;

namespace FillLyric {
    class LyricRulePage : public QObject {
        Q_OBJECT
    public:
        explicit LyricRulePage(QWindow *owner);

    protected:
        void showWarning(const QString &title, const QString &message);
        static QStringList ruleLines(const QString &text);
    };
}
