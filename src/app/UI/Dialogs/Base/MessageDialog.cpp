#include "MessageDialog.h"
#include "UI/Quick/ScreenControlRaster.h"
#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QQuickItem>
#include <QQuickWidget>
#include <QVBoxLayout>

MessageDialog::MessageDialog(const QString &title, const QString &message, WindowDialogs::Owner parent)
    : Dialog(parent) {
    setWindowTitle(title);
    setModal(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    const auto bodyLayout = new QVBoxLayout(body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(12);

    setMessage(message);
}

void MessageDialog::showEvent(QShowEvent *event) {
    Dialog::showEvent(event);
    // QWidget's initial size hint can use a different width than the final window
    // (for example when constrained by a narrow screen or an explicit width).
    // Recompute the wrapped text height at the actual width before it is painted.
    layout()->activate();
    const int requiredHeight = layout()->totalHeightForWidth(width());
    if (requiredHeight > height())
        resize(width(), requiredHeight);
}

void MessageDialog::addCheckBox(const QString &text) {
    if (m_checkBox)
        return;
    registerScreenControls();
    auto *view = createBodyView();
    view->setInitialProperties({{"text", text}, {"colors", dialogColors()}, {"font", font()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/DialogCheckBox.qml")));
    m_checkBox = view->rootObject();
    if (!m_checkBox)
        qFatal("The message checkbox could not be loaded");
    const auto resize = [this, view] {
        view->setMinimumWidth(qCeil(m_checkBox->implicitWidth()));
        view->setFixedHeight(qCeil(m_checkBox->implicitHeight()));
    };
    connect(m_checkBox, &QQuickItem::implicitHeightChanged, view, resize);
    connect(m_checkBox, &QQuickItem::implicitWidthChanged, view, resize);
    connect(this, &Dialog::dialogColorsChanged, view,
            [this] { m_checkBox->setProperty("colors", dialogColors()); });
    observeQuickWidgetOrigin(*view, *m_checkBox, [this](QPointF pos) {
        m_checkBox->setProperty("rootOrigin", pos);
    });
    resize();
    body()->layout()->addWidget(view);
}

bool MessageDialog::isCheckBoxChecked() const {
    return m_checkBox && m_checkBox->property("checked").toBool();
}

void MessageDialog::addButton(const QString &text, int buttonId, QDialogButtonBox::ButtonRole role) {
    auto *button = new Button(text, this);
    if (buttons.isEmpty())
        button->setDefault(true);
    buttonBar()->addButton(button, role);

    buttons[buttonId] = button;

    connect(button, &QPushButton::clicked, this,
            [this, buttonId] { handleButtonClicked(buttonId); });
}

void MessageDialog::addAccentButton(const QString &text, int buttonId,
                                  QDialogButtonBox::ButtonRole role) {
    auto *button = new AccentButton(text, this);
    if (buttons.isEmpty())
        button->setDefault(true);
    buttonBar()->addButton(button, role);

    buttons[buttonId] = button;

    connect(button, &QPushButton::clicked, this,
            [this, buttonId] { handleButtonClicked(buttonId); });
}

void MessageDialog::handleButtonClicked(const int buttonId) {
    clickedButtonId = buttonId;
    accept();
}

int MessageDialog::exec() {
    Dialog::exec();
    return clickedButtonId;
}
