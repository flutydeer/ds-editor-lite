#include "QuantizeDialog.h"

#include "UI/Utils/QuantizeOptions.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>

#include <QQuickItem>
#include <QQuickWidget>
#include <QStyle>
#include <QVBoxLayout>

QuantizeDialog::QuantizeDialog(QWidget *parent) : OKCancelDialog(parent) {
    setWindowTitle(tr("Quantize"));
    setTitle(tr("Quantize"));

    auto *view = new QQuickWidget(body());
    view->setObjectName(QStringLiteral("quantizeForm"));
    view->setFocusPolicy(Qt::StrongFocus);
    view->setClearColor(Qt::transparent);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    installEditorQuickIcons(*view->engine());
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view);
    view->setInitialProperties({
        {"controller", QVariant::fromValue(this)}, {"controlFont", font()},
        {"divisions", QuantizeOptions::strings()}, {"rowSpacing", layout->spacing()},
        {"columnSpacing", style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing)}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/QuantizeForm.qml")));
    if (auto *form = view->rootObject()) {
        const auto resizeToContent = [view, form] {
            view->setFixedHeight(qCeil(form->implicitHeight()));
        };
        connect(form, &QQuickItem::implicitHeightChanged, view, resizeToContent);
        resizeToContent();
    }

    connect(okButton(), &AccentButton::clicked, this, &QDialog::accept);
    connect(cancelButton(), &Button::clicked, this, &QDialog::reject);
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
