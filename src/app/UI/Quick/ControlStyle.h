#pragma once

#include <QFont>
#include <QObject>

void registerScreenControls();

class ControlStyle final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY controlFontChanged)
    Q_PROPERTY(bool showMnemonics READ showMnemonics CONSTANT)
public:
    explicit ControlStyle(QObject *parent = nullptr);
    QFont controlFont() const;
    Q_INVOKABLE static int widestText(const QStringList &labels, const QFont &font);
    Q_INVOKABLE static int listItemHeight(const QFont &font, int iconSize);
    Q_INVOKABLE static int menuRowHeight(const QFont &font, int iconSize = 16);
    static int menuRowHeight(int textHeight, int iconSize);

    Q_INVOKABLE static constexpr int menuSeparatorHeight() {
        return 5;
    }
    Q_INVOKABLE static constexpr int tableHeaderHeight() {
        return 32;
    }
    Q_INVOKABLE static constexpr int tableHeaderPadding() {
        return 4;
    }
    Q_INVOKABLE static constexpr int tableHeaderDividerWidth() {
        return 1;
    }
    Q_INVOKABLE static constexpr int tableHeaderTextInsets() {
        return 2 * tableHeaderPadding() + tableHeaderDividerWidth();
    }

    static bool showMnemonics();
    Q_INVOKABLE static QString mnemonicText(const QString &text, bool underline = false);

signals:
    void controlFontChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};
