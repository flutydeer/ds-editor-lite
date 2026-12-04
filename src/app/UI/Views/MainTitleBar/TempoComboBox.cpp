#include "TempoComboBox.h"

#include "TempoPopupWidget.h"

#include <lite/MusicBase/Tempo.h>

#include <QLocale>
#include <cmath>

TempoComboBox::TempoComboBox(QObject *parent) : PopupInlineEditLabel(parent) {
    m_popup = new TempoPopupWidget(parent);
    setPopupWindow(m_popup);

    connect(m_popup, &TempoPopupWidget::tempoSelected, this,
            [this](double tempo) { emit tempoChanged(tempo); });
}

void TempoComboBox::submitText(const QString &text) {
    bool ok = false;
    const double tempo = QLocale().toDouble(text.trimmed(), &ok);
    if (ok && std::isfinite(tempo) && tempo > 0.0)
        emit tempoChanged(tempo);
}

void TempoComboBox::setTempo(const double tempo) {
    m_tempo = tempo;
    setText(Tempo::formatValue(tempo));
}

void TempoComboBox::preparePopup() {
    m_popup->setTempo(m_tempo);
}

void TempoComboBox::presentPopup(const QPoint &globalPos) {
    m_popup->showAt(globalPos);
}
