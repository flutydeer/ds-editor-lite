#include "QuantizeDialog.h"

#include "UI/Utils/QuantizeOptions.h"
#include <QQuickItem>

QuantizeDialog::QuantizeDialog(WindowDialogs::Owner parent) : OKCancelDialog(parent) {
    setTitle(tr("Quantize"));
    setHeading(tr("Quantize"));
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/QuantizeForm.qml")), {
        {"controller", QVariant::fromValue(this)},
        {"divisions", QuantizeOptions::strings()}});
    fitToForm();
    const auto updateMinimumHeight = [this, form] {
        setMinimumHeight(chromeHeight() + qCeil(form->implicitHeight()));
    };
    connect(form, &QQuickItem::implicitHeightChanged, this, updateMinimumHeight);
    updateMinimumHeight();
}

void QuantizeDialog::setQuantize(int quantize) {
    const int index = QuantizeOptions::indexOf(quantize);
    if (m_gridIndex != index) {
        m_gridIndex = index;
        emit gridChanged();
    }
}

int QuantizeDialog::quantize() const {
    return QuantizeOptions::values().value(m_gridIndex, 16);
}
