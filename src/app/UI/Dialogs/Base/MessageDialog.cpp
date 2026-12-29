#include "MessageDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQuickItem>
#include <QScreen>


MessageDialog::MessageDialog(const QString &title, const QString &message, WindowDialogs::Owner parent)
    : QuickDialogWindow(sharedEditorQmlEngine(), parent), m_summary{{}, message} {
    setTitle(title);
    connect(this, &QuickDialogWindow::closed, this, [this] { emit buttonChosen(m_choice); });
    setModality(Qt::ApplicationModal);
    setMinimumWidth(320);
    resize(320, 120);
    setBodySource(QUrl(QStringLiteral("qrc:/ui/MessageForm.qml")),
                  {{"dialog", QVariant::fromValue(this)}});
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &MessageDialog::refreshText);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            &MessageDialog::refreshText);
}

QString MessageDialog::standardButtonText(const char *source) {
    return QCoreApplication::translate("QPlatformTheme", source);
}

void MessageDialog::setHeading(const QString &heading) {
    m_summary.heading = heading;
    refreshText();
}

void MessageDialog::showNotice(const QString &title, const QString &heading, const QString &message,
                               const QString &closeText, WindowDialogs::Owner parent) {
    auto *dialog = new MessageDialog(title, message, parent);
    dialog->setHeading(heading);
    dialog->setModality(Qt::NonModal);
    dialog->setShowWithoutActivating();
    dialog->addAccentButton(closeText, DialogCommand::Close, DialogCommand::RejectRole);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    dialog->show();
}

void MessageDialog::confirmDestructive(QuickDialogWindow &owner, const QString &title,
                                      const QString &message, const QString &action,
                                      std::function<void()> confirmed) {
    auto *dialog = new MessageDialog(title, message, &owner);
    dialog->setProjectModal();
    dialog->addButton(tr("Cancel"), DialogCommand::Cancel, DialogCommand::RejectRole);
    dialog->addButton(action, DialogCommand::Discard, DialogCommand::DestructiveRole);
    connect(&owner, &QuickDialogWindow::closed, dialog, &MessageDialog::reject);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(dialog, &MessageDialog::buttonChosen, &owner,
            [&owner, confirmed = std::move(confirmed)](int choice) {
                if (choice == DialogCommand::Discard && owner.isVisible())
                    confirmed();
            });
    dialog->show();
    dialog->requestActivate();
}

void MessageDialog::setMessageBottomMargin(int margin) {
    m_bottomMargin = margin;
    refreshText();
}

void MessageDialog::setMessage(const QString &message) {
    m_summary.description = message;
    refreshText();
}

void MessageDialog::setStatusIcon(StatusIcon icon) {
    m_statusIcon = icon;
    refreshStatusIcon();
    if (isVisible())
        fitContent();
}

void MessageDialog::refreshStatusIcon() {
    m_iconSource = dialogIconSource(m_statusIcon, dialogIconSize, devicePixelRatio());
    m_iconSize = m_iconSource.isEmpty() ? 0 : dialogIconSize;
    emit iconChanged();
}

void MessageDialog::setDetailedText(const QString &text) {
    m_details = text;
    setDetailsExpanded(false);
}

void MessageDialog::setDetailsExpanded(bool expanded) {
    m_expanded = expanded;
    emit detailsChanged();
    if (isVisible())
        fitContent();
}

void MessageDialog::refreshText() {
    emit summaryChanged();
    if (m_statusIcon != StatusIcon::None)
        refreshStatusIcon();
    if (isVisible())
        fitContent();
}

void MessageDialog::addCheckBox(const QString &text) {
    if (m_checkBoxText.isEmpty()) {
        m_checkBoxText = text;
        emit checkBoxTextChanged();
        if (isVisible())
            fitContent();
    }
}

void MessageDialog::appendButton(const QString &text, int id, DialogCommand::ButtonRole role,
                                 bool accent) {
    m_commands.append(DialogCommand{id, text, role, accent});
    emit commandsChanged();
    if (isVisible())
        fitContent();
}

void MessageDialog::addButton(const QString &text, int id, DialogCommand::ButtonRole role) {
    appendButton(text, id, role, false);
}

void MessageDialog::addAccentButton(const QString &text, int id, DialogCommand::ButtonRole role) {
    appendButton(text, id, role, true);
}

void MessageDialog::applyContentSize(int controlsWidth, int extraHeight) {
    if (!sceneReady())
        return;
    const int summaryMargins = 24 + (m_iconSize ? m_iconSize + 8 : 0);
    const int preferred = qMax(controlsWidth, m_summary.preferredWidth() + summaryMargins);
    // Ordinary dialogs wrap at two thirds of the full screen before applying control minima.
    const int preferredWidthLimit = m_statusIcon == StatusIcon::None
                                        ? screen()->geometry().width() * 2 / 3
                                        : screen()->availableGeometry().width();
    const int fittedWidth = qMax(controlsWidth, qMin(preferred, preferredWidthLimit));
    const int maxWidth = qMax(minimumWidth(), maximumWidth());
    const int targetWidth = qBound(minimumWidth(), qMax(width(), fittedWidth), maxWidth);
    // Reflow at the chosen width if it is narrower than the label's preferred measure.
    const int lineWidth = qMax(1, qMin(preferred, targetWidth) - summaryMargins);
    const int summaryHeight = qMax(m_summary.heightForWidth(lineWidth), 12 + m_iconSize);
    resize(targetWidth, qRound(titleBarHeight()) + summaryHeight + extraHeight);
    rootObject()->setSize(size());
}

void MessageDialog::showEvent(QShowEvent *event) {
    m_choice = -1;
    if (sceneReady())
        fitContent();
    QuickDialogWindow::showEvent(event);
    if (sceneReady())
        emit presented();
}

void MessageDialog::choose(int buttonId) {
    if (!isVisible() || !sceneReady())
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
        event->accept();
        choose(focusedCommand(m_commands.constFirst().id));
        return true;
    }
    return handled;
}

int MessageDialog::exec() {
    return runModal() ? m_choice : -1;
}
