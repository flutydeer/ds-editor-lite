#include "QuickFormDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMetaProperty>
#include <QQuickItem>
#include <QScreen>
#include <QtMath>
#include <utility>

namespace {
    QVariantMap formMargins(const QMargins &margins) {
        return {{"left", margins.left()}, {"right", margins.right()},
                {"top", margins.top()}, {"bottom", margins.bottom()}};
    }

    void setPageProperty(QQuickItem *page, const char *name, const QVariant &value) {
        if (!page)
            return;
        const auto *meta = page->metaObject();
        const int index = meta->indexOfProperty(name);
        if (index >= 0 && meta->property(index).isWritable())
            page->setProperty(name, value);
    }
}

QuickFormDialog::QuickFormDialog(WindowDialogs::Owner owner, Frame frame)
    : QuickDialogWindow(sharedEditorQmlEngine(), owner, frame) {
    // X11 uses this minimum size when a form sets its initial geometry in showEvent.
    setMinimumSize({320, 1});
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        updateHeader();
        emit dialogColorsChanged();
    });
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this, [this] {
        if (bodyItem())
            bodyItem()->setProperty("controlFont", QGuiApplication::font());
        setPageProperty(m_form, "controlFont", QGuiApplication::font());
        updateHeader();
    });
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
    if (bodyItem())
        return;
    auto *shell = setBodySource(QUrl(QStringLiteral("qrc:/ui/QuickFormPage.qml")),
        {{"dialog", QVariant::fromValue(this)}, {"controlFont", QGuiApplication::font()},
         {"formMargins", formMargins(m_margins)}});
    connect(shell, SIGNAL(chosen(int)), this, SIGNAL(commandTriggered(int)));
    connect(shell, SIGNAL(formOriginChanged()), this, SLOT(updateFormOrigin()));
    updateHeader();
    updateCommands();
}

QVariantMap QuickFormDialog::dialogColors() const {
    return dialogControlColors();
}

void QuickFormDialog::setHeading(const QString &heading) {
    if (m_heading == heading)
        return;
    m_heading = heading;
    updateHeader();
    emit formMetricsChanged();
}

void QuickFormDialog::setDescription(const QString &description) {
    if (m_description == description)
        return;
    m_description = description;
    updateHeader();
    emit formMetricsChanged();
}

void QuickFormDialog::updateHeader() {
    if (!bodyItem())
        return;
    const auto ink = ThemeManager::instance()->semanticColor(QStringLiteral("text.primary"));
    bodyItem()->setProperty("heading", dialogLabelDescription(m_heading, dialogHeadingFont(), ink));
    bodyItem()->setProperty("description", dialogLabelDescription(m_description, QGuiApplication::font(), ink));
}

void QuickFormDialog::setFormMargins(const QMargins &margins) {
    m_margins = margins;
    if (bodyItem())
        bodyItem()->setProperty("formMargins", formMargins(margins));
}

QQuickItem *QuickFormDialog::setFormSource(const QUrl &source, const QVariantMap &properties) {
    delete std::exchange(m_form, nullptr);
    if (source.isEmpty())
        return nullptr;
    ensureFormShell();
    auto *pane = bodyItem()->property("formPane").value<QQuickItem *>();
    m_form = createEditorSceneItem(*engine(), *pane, source, properties);
    updateFormOrigin();
    return m_form;
}

void QuickFormDialog::updateFormOrigin() {
    if (m_form)
        setPageProperty(m_form, "rootOrigin", bodyItem()->property("formOrigin"));
}

void QuickFormDialog::setCommands(const QList<Command> &commands) {
    if (m_commands != commands) {
        m_commands = commands;
        updateCommands();
    }
}

void QuickFormDialog::setDefaultCommand(int id) {
    if (m_defaultCommand != id) {
        m_defaultCommand = id;
        updateCommands();
    }
}

void QuickFormDialog::updateCommands() {
    if (!bodyItem())
        return;
    QVariantList definitions;
    for (const auto &command : m_commands) {
        definitions.append(QVariantMap{{"id", command.id}, {"text", command.text},
            {"role", int(command.role)}, {"accent", command.accent},
            {"enabled", command.enabled}, {"toolTip", command.toolTip}});
    }
    const int defaultId = m_commands.isEmpty() ? -1 : m_defaultCommand.value_or(m_commands.first().id);
    QMetaObject::invokeMethod(bodyItem(), "setCommands", Q_ARG(QVariant, definitions), Q_ARG(int, defaultId));
}

int QuickFormDialog::chromeHeight(int preferredWidth) const {
    const int titleHeight = rootObject()
        ? qRound(rootObject()->property("titleBar").value<QQuickItem *>()->height()) : 0;
    const int windowWidth = preferredWidth >= 0 ? preferredWidth : qMax(width(), minimumWidth());
    const int available = qMax(1, windowWidth - 24);
    const auto labelHeight = [available, preferredWidth](const QString &text, const QFont &font) {
        const int wrapped = dialogLabelSize(text, font, available).height();
        if (preferredWidth >= 0)
            return wrapped;
        // A dialog can ask for its size before the first layout pass. Keep the
        // preferred paragraph height even when the window's minimum width is larger.
        return qMax(dialogLabelSize(text, font).height(), wrapped);
    };
    int headerHeight = 0;
    if (!m_heading.isEmpty() || !m_description.isEmpty()) {
        headerHeight = 12 + labelHeight(m_heading, dialogHeadingFont()) +
                       labelHeight(m_description, QGuiApplication::font());
        if (!m_heading.isEmpty() && !m_description.isEmpty())
            headerHeight += 8;
    }
    return titleHeight + headerHeight + m_margins.top() + m_margins.bottom() +
           (m_commands.isEmpty() ? 0 : 12 + 52);
}

void QuickFormDialog::resizeToFormHint() {
    const int labelWidth = qMax(dialogLabelSize(m_heading, dialogHeadingFont()).width(),
                                dialogLabelSize(m_description, QGuiApplication::font()).width());
    const int formWidth = qCeil(m_form->implicitWidth()) + m_margins.left() + m_margins.right();
    const int preferredWidth = qMax(formWidth, labelWidth + 24);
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

void QuickFormDialog::accept() { finish(Accepted); }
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
        const auto *focus = activeFocusItem();
        const auto focusedId = focus ? focus->property("commandId") : QVariant{};
        const auto id = focusedId.isValid() ? focusedId.toInt() : m_defaultCommand.value_or(m_commands.first().id);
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
