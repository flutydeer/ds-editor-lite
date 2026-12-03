#pragma once

#include <QQuickWidget>
#include <optional>

class DialogHeader final : public QQuickWidget {
    Q_OBJECT
public:
    explicit DialogHeader(QWidget *parent);
    void setTitle(const QString &text);
    void setMessage(const QString &text);
    QString message() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;

protected:
    void changeEvent(QEvent *event) override;

private:
    struct Label {
        QString text;
        QFont font;
        QSize preferred;
        QSize minimum;
        bool rich = false;
    };

    void refresh();
    void styleLabel(std::optional<Label> &label, const char *name, const char *property);
    QSize combinedSize(bool minimum) const;

    std::optional<Label> m_title;
    std::optional<Label> m_message;
};
