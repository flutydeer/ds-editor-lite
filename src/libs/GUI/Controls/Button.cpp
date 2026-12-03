#include <QMouseEvent>
#include <QStyleOptionButton>

#include <lite/GUI/Controls/Button.h>

Button::Button(QWidget *parent) : QPushButton(parent) {
    initUi();
}

Button::Button(const QString &text, QWidget *parent) : QPushButton(text, parent) {
    initUi();
}

Button::Button(const QIcon &icon, const QString &text, QWidget *parent)
    : QPushButton(icon, text, parent) {
    initUi();
}

void Button::initUi() {
    setAttribute(Qt::WA_StyledBackground);
}

QStyleOptionButton Button::styleOption() const {
    QStyleOptionButton option;
    initStyleOption(&option);
    return option;
}

void Button::mousePressEvent(QMouseEvent *event) {
    QPushButton::mousePressEvent(event);
    event->ignore();
}

void Button::wheelEvent(QWheelEvent *event) {
    if (processWheelEventPolicy(this, event))
        return;
    QPushButton::wheelEvent(event);
}
