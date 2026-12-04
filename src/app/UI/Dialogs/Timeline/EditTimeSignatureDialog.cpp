#include "EditTimeSignatureDialog.h"

#include "UI/Views/Common/TimeSignatureEditWidget.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>

#include <QVBoxLayout>

EditTimeSignatureDialog::EditTimeSignatureDialog(const int barIndex, const int numerator,
                                                 const int denominator, WindowDialogs::Owner parent)
    : OKCancelDialog(parent) {
    setWindowTitle(tr("Time Signature"));
    setTitle(tr("Time Signature"));
    // Bars are 0-based in the model but displayed 1-based
    setMessage(tr("Bar %1").arg(barIndex + 1));

    m_editWidget = new TimeSignatureEditWidget;
    m_editWidget->setTimeSignature(numerator, denominator);

    const auto bodyLayout = new QVBoxLayout(body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->addWidget(m_editWidget);

    connect(m_editWidget, &TimelineMarkerView::returnPressed, this, &QDialog::accept);
    connect(okButton(), &AccentButton::clicked, this, [this] {
        if (m_editWidget->finishEditing())
            accept();
    });
    connect(cancelButton(), &Button::clicked, this, &QDialog::reject);
}

int EditTimeSignatureDialog::numerator() const {
    return m_editWidget->numerator();
}

int EditTimeSignatureDialog::denominator() const {
    return m_editWidget->denominator();
}
