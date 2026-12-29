#include "QuickFormDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include <lite/Support/ObjectContext.h>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQuickItem>
#include <QScreen>
#include <QtMath>
#include <utility>

QuickFormDialog::QuickFormDialog(WindowDialogs::Owner owner, Frame frame)
    : QuickDialogWindow(sharedEditorQmlEngine(), owner, frame) {
    // X11 uses this minimum size when a form sets its initial geometry in showEvent.
    setMinimumSize({320, 1});
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            &QuickFormDialog::summaryChanged);
    connect(this, &QuickDialogWindow::closed, this, [this] {
        if (!std::exchange(m_presented, false))
            return;
        const int result = m_result;
        const QPointer<QuickFormDialog> guard(this);
        if (result == Accepted)
            emit accepted();
        else
            emit rejected();
        if (guard)
            emit finished(result);
    });
}

void QuickFormDialog::ensureFormShell() {
    if (bodyItem() && (m_formPane || m_form))
        return;
    setBodySource(QUrl(QStringLiteral("qrc:/ui/QuickFormPage.qml")),
                  {{"dialog", QVariant::fromValue(this)}});
}

void QuickFormDialog::setHeading(const QString &heading) {
    if (m_summary.heading == heading)
        return;
    m_summary.heading = heading;
    emit summaryChanged();
    emit formMetricsChanged();
}

void QuickFormDialog::setDescription(const QString &description) {
    if (m_summary.description == description)
        return;
    m_summary.description = description;
    emit summaryChanged();
    emit formMetricsChanged();
}

void QuickFormDialog::attachForm(QQuickItem *pane) {
    m_formPane = pane;
}

void QuickFormDialog::updateChrome(int footerHeight) {
    m_footerHeight = footerHeight;
    emit formMetricsChanged();
}

void QuickFormDialog::setContentMinimum(qreal width, qreal height) {
    m_contentMinimum = {qCeil(width), qCeil(height)};
}

void QuickFormDialog::setFormMargins(const QMargins &margins) {
    if (m_margins == margins)
        return;
    m_margins = margins;
    emit formMarginsChanged();
}

QQuickItem *QuickFormDialog::setFormSource(const QUrl &source, const QVariantMap &properties) {
    delete std::exchange(m_form, nullptr);
    if (source.isEmpty())
        return nullptr;
    ensureFormShell();
    m_contentMinimum = {0, 0};
    m_form = loadDialogItem(m_formPane, source, properties);
    return m_form;
}

void QuickFormDialog::setCommands(const QList<Command> &commands) {
    if (m_commands != commands) {
        m_commands = commands;
        emit commandsChanged();
    }
}

void QuickFormDialog::setDefaultCommand(int id) {
    if (m_defaultCommand != id) {
        m_defaultCommand = id;
        emit commandsChanged();
    }
}

int QuickFormDialog::defaultCommand() const {
    return m_commands.isEmpty() ? -1 : m_defaultCommand.value_or(m_commands.first().id);
}

bool QuickFormDialog::triggerDefaultCommand() {
    if (!sceneReady())
        return false;
    const int id = defaultCommand();
    for (const auto &command : m_commands) {
        if (command.id != id)
            continue;
        if (!command.enabled)
            return false;
        emit commandTriggered(id);
        return true;
    }
    return false;
}

int QuickFormDialog::chromeHeight(int preferredWidth) const {
    const int windowWidth = preferredWidth >= 0 ? preferredWidth : qMax(width(), minimumWidth());
    const int headerHeight = m_summary.heightForWidth(qMax(1, windowWidth - 24), preferredWidth < 0);
    return qRound(titleBarHeight()) + headerHeight + m_margins.top() + m_margins.bottom() +
           m_footerHeight;
}

void QuickFormDialog::resizeToFormHint() {
    if (!sceneReady() || !m_form)
        return;
    const int formWidth = qCeil(m_form->implicitWidth()) + m_margins.left() + m_margins.right();
    const int preferredWidth = qMax(formWidth, m_summary.preferredWidth() + 24);
    // Reflow the two labels at their shared layout width before applying the window minimum.
    const QSize preferred(preferredWidth,
                          qCeil(m_form->implicitHeight()) + chromeHeight(preferredWidth));
    const auto display = screen()->size();
    const QSize initialLimit(display.width() * 2 / 3, display.height() * 2 / 3);
    resize(preferred.boundedTo(initialLimit).expandedTo(minimumSize()));
}

void QuickFormDialog::showEvent(QShowEvent *event) {
    ensureFormShell();
    m_result = Rejected;
    m_presented = true;
    QuickDialogWindow::showEvent(event);
}

int QuickFormDialog::exec() {
    return runModal() ? m_result : Rejected;
}

void QuickFormDialog::finish(int result) {
    m_result = result;
    if (isVisible())
        dismissWindow();
    else if (m_presented)
        emit closed();
}

void QuickFormDialog::accept() {
    finish(sceneReady() ? Accepted : Rejected);
}
void QuickFormDialog::reject() { finish(Rejected); }

void QuickFormDialog::closeEvent(QCloseEvent *event) {
    const QPointer<QuickFormDialog> guard(this);
    reject();
    event->setAccepted(!guard || !isVisible());
}

bool QuickFormDialog::event(QEvent *event) {
    const bool keyPress = event->type() == QEvent::KeyPress;
    if (keyPress)
        event->ignore();
    const QPointer<QuickFormDialog> guard(this);
    const bool handled = QuickDialogWindow::event(event);
    if (!guard || !keyPress || event->isAccepted())
        return handled;
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *key = static_cast<QKeyEvent *>(event);
    if (key->matches(QKeySequence::Cancel)) {
        event->accept();
        reject();
        return true;
    }
    if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !m_commands.isEmpty()) {
        const int id = focusedCommand(defaultCommand());
        for (const auto &command : m_commands) {
            if (command.id == id && command.enabled) {
                event->accept();
                emit commandTriggered(id);
                return true;
            }
        }
    }
    return handled;
}
