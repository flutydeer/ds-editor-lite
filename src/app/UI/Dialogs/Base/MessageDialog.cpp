#include "MessageDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconSource.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QApplication>
#include <QCloseEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQuickItem>
#include <QScreen>
#include <QStyle>
#include <QTextDocument>
#include <algorithm>


MessageDialog::MessageDialog(const QString &title, const QString &message, WindowDialogs::Owner parent)
    : QuickDialogWindow(sharedEditorQmlEngine(), parent), m_message(message) {
    setTitle(title);
    connect(this, &QuickDialogWindow::closed, this, [this] { emit buttonChosen(m_choice); });
    setModality(Qt::ApplicationModal);
    setMinimumWidth(320);
    resize(320, 120);
    setBodySource(QUrl(QStringLiteral("qrc:/ui/MessageForm.qml")),
                  {{"dialog", QVariant::fromValue(this)}, {"colors", dialogControlColors()},
                   {"controlFont", QGuiApplication::font()}});
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &MessageDialog::refreshText);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            &MessageDialog::refreshText);
    refreshText();
}

void MessageDialog::setHeading(const QString &heading) {
    m_heading = heading;
    refreshText();
}

void MessageDialog::showNotice(const QString &title, const QString &heading, const QString &message,
                               const QString &closeText, WindowDialogs::Owner parent) {
    auto *dialog = new MessageDialog(title, message, parent);
    dialog->setHeading(heading);
    dialog->setModality(Qt::NonModal);
    dialog->setShowWithoutActivating();
    dialog->addAccentButton(closeText, QDialogButtonBox::Close, QDialogButtonBox::RejectRole);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    dialog->show();
}

void MessageDialog::confirmDestructive(QuickDialogWindow &owner, const QString &title,
                                      const QString &message, const QString &action,
                                      std::function<void()> confirmed) {
    auto *dialog = new MessageDialog(title, message, &owner);
    dialog->setProjectModal();
    dialog->addButton(tr("Cancel"), QDialogButtonBox::Cancel, QDialogButtonBox::RejectRole);
    dialog->addButton(action, QDialogButtonBox::Discard, QDialogButtonBox::DestructiveRole);
    connect(&owner, &QuickDialogWindow::closed, dialog, &MessageDialog::reject);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(dialog, &MessageDialog::buttonChosen, &owner,
            [&owner, confirmed = std::move(confirmed)](int choice) {
                if (choice == QDialogButtonBox::Discard && owner.isVisible())
                    confirmed();
            });
    dialog->show();
    dialog->requestActivate();
}

void MessageDialog::setMessage(const QString &message) {
    m_message = message;
    refreshText();
}

void MessageDialog::setStatusIcon(StatusIcon icon) {
    m_statusIcon = icon;
    refreshStatusIcon();
    if (isVisible())
        fitContent();
}

void MessageDialog::refreshStatusIcon() {
    auto pixmap = QStyle::SP_MessageBoxInformation;
    switch (m_statusIcon) {
        case StatusIcon::Information:
            break;
        case StatusIcon::Warning:
            pixmap = QStyle::SP_MessageBoxWarning;
            break;
        case StatusIcon::Critical:
            pixmap = QStyle::SP_MessageBoxCritical;
            break;
        case StatusIcon::None:
            bodyItem()->setProperty("statusIconSource", QUrl{});
            bodyItem()->setProperty("statusIconSize", 0);
            return;
    }
    const auto *style = QApplication::style();
    const int size = style->pixelMetric(QStyle::PM_MessageBoxIconSize);
    const auto source = quickIconSource(style->standardIcon(pixmap), QSize(size, size),
                                        devicePixelRatio(), QIcon::Normal);
    bodyItem()->setProperty("statusIconSource", QUrl(source));
    bodyItem()->setProperty("statusIconSize", source.isEmpty() ? 0 : size);
}

void MessageDialog::setDetailedText(const QString &text) {
    bodyItem()->setProperty("detailedText", text);
    setDetailsExpanded(false);
}

void MessageDialog::setDetailsExpanded(bool expanded) {
    bodyItem()->setProperty("detailsExpanded", expanded);
    if (isVisible())
        fitContent();
}

void MessageDialog::refreshText() {
    const auto colors = dialogControlColors();
    const auto ink = colors.value(QStringLiteral("text.primary")).value<QColor>();
    bodyItem()->setProperty("colors", colors);
    bodyItem()->setProperty("controlFont", QGuiApplication::font());
    bodyItem()->setProperty("heading", dialogLabelDescription(m_heading, dialogHeadingFont(), ink));
    bodyItem()->setProperty("description", dialogLabelDescription(m_message, QGuiApplication::font(), ink));
    if (m_statusIcon != StatusIcon::None)
        refreshStatusIcon();
    if (isVisible())
        fitContent();
}

void MessageDialog::addCheckBox(const QString &text) {
    if (m_checkBoxText.isEmpty()) {
        m_checkBoxText = text;
        bodyItem()->setProperty("checkBoxText", text);
        if (isVisible())
            fitContent();
    }
}

bool MessageDialog::isCheckBoxChecked() const {
    return bodyItem()->property("checked").toBool();
}

void MessageDialog::appendButton(const QString &text, int id, QDialogButtonBox::ButtonRole role,
                                 bool accent) {
    m_commands.append(DialogCommand{id, text, role, accent});
    emit commandsChanged();
    if (isVisible())
        fitContent();
}

void MessageDialog::addButton(const QString &text, int id, QDialogButtonBox::ButtonRole role) {
    appendButton(text, id, role, false);
}

void MessageDialog::addAccentButton(const QString &text, int id, QDialogButtonBox::ButtonRole role) {
    appendButton(text, id, role, true);
}

void MessageDialog::fitContent() {
    const auto font = QGuiApplication::font();
    qreal commandWidth = 0;
    QMetaObject::invokeMethod(bodyItem(), "commandsWidth", Q_RETURN_ARG(qreal, commandWidth));
    const auto titleFont = dialogHeadingFont();
    const QSize choice = m_checkBoxText.isEmpty() ? QSize(0, 0)
                                                   : bodyItem()->property("checkBoxSize").toSize();
    const int iconSize = bodyItem()->property("statusIconSize").toInt();
    const int summaryMargins = 24 + (iconSize ? iconSize + 8 : 0);
    const int controlsWidth = qMax(qCeil(commandWidth), choice.width() + 24);
    const int preferred = std::max({controlsWidth,
                                    dialogLabelSize(m_heading, titleFont).width() + summaryMargins,
                                    dialogLabelSize(m_message, font).width() + summaryMargins});
    // Ordinary dialogs wrap at two thirds of the full screen before applying control minima.
    const int preferredWidthLimit = m_statusIcon == StatusIcon::None
                                        ? screen()->geometry().width() * 2 / 3
                                        : screen()->availableGeometry().width();
    const int fittedWidth = qMax(controlsWidth, qMin(preferred, preferredWidthLimit));
    const int maxWidth = qMax(minimumWidth(), maximumWidth());
    const int targetWidth = qBound(minimumWidth(), qMax(width(), fittedWidth), maxWidth);
    // Reflow at the chosen width if it is narrower than the label's preferred measure.
    const int lineWidth = qMax(1, qMin(preferred, targetWidth) - summaryMargins);
    const auto *titleBar = rootObject()->property("titleBar").value<QQuickItem *>();
    int summaryHeight = 12 + dialogLabelSize(m_heading, titleFont, lineWidth).height() +
                        dialogLabelSize(m_message, font, lineWidth).height();
    if (!m_heading.isEmpty() && !m_message.isEmpty())
        summaryHeight += 8;
    int height = qRound(titleBar->height()) + qMax(summaryHeight, 12 + iconSize);
    if (!m_checkBoxText.isEmpty())
        height += 12 + choice.height();
    else if (!m_message.isEmpty())
        height += bodyItem()->property("messageBottomMargin").toInt();
    height += qCeil(bodyItem()->property("detailControlsHeight").toReal());
    height += bodyItem()->property("commandAreaHeight").toInt();
    resize(targetWidth, height);
    rootObject()->setSize(size());
}

void MessageDialog::showEvent(QShowEvent *event) {
    m_choice = -1;
    fitContent();
    QuickDialogWindow::showEvent(event);
    QMetaObject::invokeMethod(bodyItem(), "prepareForShow");
}

void MessageDialog::choose(int buttonId) {
    if (!isVisible())
        return;
    m_choice = buttonId;
    dismissWindow();
}

void MessageDialog::closeEvent(QCloseEvent *event) {
    reject();
    event->accept();
}

void MessageDialog::reject() {
    choose(-1);
}

bool MessageDialog::event(QEvent *event) {
    if (event->type() == QEvent::DevicePixelRatioChange && m_statusIcon != StatusIcon::None)
        refreshStatusIcon();
    const bool keyPress = event->type() == QEvent::KeyPress;
    if (keyPress)
        event->ignore();
    const QPointer<MessageDialog> guard(this);
    const bool handled = QuickDialogWindow::event(event);
    if (!guard || !keyPress || event->isAccepted())
        return handled;
    auto *key = static_cast<QKeyEvent *>(event);
    if (key->matches(QKeySequence::Cancel)) {
        event->accept();
        reject();
        return true;
    }
    if (!m_commands.isEmpty() && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
        auto *focus = activeFocusItem();
        const QVariant command = focus ? focus->property("commandId") : QVariant{};
        event->accept();
        choose(command.isValid() ? command.toInt() : m_commands.constFirst().id);
        return true;
    }
    return handled;
}

int MessageDialog::exec() {
    return runModal() ? m_choice : -1;
}
