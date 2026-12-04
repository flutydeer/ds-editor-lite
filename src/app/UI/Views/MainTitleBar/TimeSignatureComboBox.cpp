#include "TimeSignatureComboBox.h"

#include "UI/Views/Common/TimeSignaturePopupWidget.h"

#include <QLocale>

TimeSignatureComboBox::TimeSignatureComboBox(QObject *parent) : PopupInlineEditLabel(parent) {
    m_popup = new TimeSignaturePopupWidget(parent);
    setPopupWindow(m_popup);

    connect(m_popup, &TimeSignaturePopupWidget::timeSignatureSelected, this,
            [this](int numerator, int denominator) {
                emit timeSignatureChanged(numerator, denominator);
            });
}

void TimeSignatureComboBox::submitText(const QString &text) {
    const auto parts = text.split(QLatin1Char('/'));
    if (parts.size() != 2)
        return;
    bool numeratorOk = false;
    bool denominatorOk = false;
    const int numerator = QLocale().toInt(parts.at(0).trimmed(), &numeratorOk);
    const int denominator = QLocale().toInt(parts.at(1).trimmed(), &denominatorOk);
    if (numeratorOk && denominatorOk && numerator > 0 && denominator > 0 &&
        (denominator & (denominator - 1)) == 0)
        emit timeSignatureChanged(numerator, denominator);
}

void TimeSignatureComboBox::setTimeSignature(const int numerator, const int denominator) {
    m_numerator = numerator;
    m_denominator = denominator;
    const QLocale locale;
    setText(locale.toString(numerator) + QStringLiteral("/") + locale.toString(denominator));
}

void TimeSignatureComboBox::preparePopup() {
    m_popup->setTimeSignature(m_numerator, m_denominator);
}

void TimeSignatureComboBox::presentPopup(const QPoint &globalPos) {
    m_popup->showAt(globalPos);
}
