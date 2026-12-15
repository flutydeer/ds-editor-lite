#pragma once

#include <QColor>
#include <QFont>
#include <lite/Tasking/TaskGlobal.h>
#include <QObject>
#include <QUrl>

void registerScreenControls();

class ControlStyle final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY controlFontChanged)
    Q_PROPERTY(QFont windowSymbolFont READ windowSymbolFont CONSTANT)
    Q_PROPERTY(bool showMnemonics READ showMnemonics CONSTANT)
    Q_PROPERTY(int dialogIconSize READ messageIconSize CONSTANT)
public:
    explicit ControlStyle(QObject *parent = nullptr);
    QFont controlFont() const;
    QFont windowSymbolFont() const;
    Q_INVOKABLE QString windowIcon(const QString &name, const QColor &tint, qreal dpr) const;
    Q_INVOKABLE static int listItemHeight(const QFont &font, int iconSize);
    static bool showMnemonics();
    int messageIconSize() const;
    Q_INVOKABLE QUrl questionIcon(qreal dpr) const;
    Q_INVOKABLE QString mnemonicText(const QString &text, bool underline) const;

    enum TaskStatus {
        Normal = TaskGlobal::Normal,
        Warning = TaskGlobal::Warning,
        Error = TaskGlobal::Error
    };
    Q_ENUM(TaskStatus)

signals:
    void controlFontChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};
