#pragma once

#include <QFont>
#include <QIcon>
#include <QObject>
#include <QUrl>

enum class DialogIcon { None, Information, Warning, Critical, Question };
inline constexpr int dialogIconSize = 32;
QUrl dialogIconSource(DialogIcon kind, int side, qreal dpr);

QString quickIconSource(const QIcon &icon, QSize size, qreal dpr, QIcon::Mode mode);

class QuickIcons final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QFont windowSymbolFont READ windowSymbolFont CONSTANT)
    Q_PROPERTY(int dialogIconSize READ messageIconSize CONSTANT)
public:
    QFont windowSymbolFont() const;
    Q_INVOKABLE QString windowIcon(const QString &name, const QColor &tint, qreal dpr) const;

    int messageIconSize() const {
        return dialogIconSize;
    }

    Q_INVOKABLE QUrl questionIcon(qreal dpr) const;
};
