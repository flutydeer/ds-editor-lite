#include "MessageDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QEventLoop>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQuickItem>
#include <QScreen>
#include <QTextDocument>
#include <algorithm>

namespace {
    QFont headingFont() {
        auto font = QGuiApplication::font();
        font.setPointSize(13);
        return font;
    }

    QVariant labelDescription(const QString &text, const QFont &font, const QColor &ink) {
        if (text.isEmpty())
            return QVariant::fromValue(nullptr);
        return QVariantMap{{"text", text}, {"font", font}, {"rich", Qt::mightBeRichText(text)},
                           {"ink", ink},
                           {"alignment", int(text.isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft)}};
    }

    QSize labelSize(const QString &text, const QFont &font, int width = -1) {
        if (text.isEmpty())
            return {0, 0};
        if (Qt::mightBeRichText(text)) {
            QTextDocument document;
            document.setDocumentMargin(0);
            document.setDefaultFont(font);
            document.setHtml(text);
            if (width < 0)
                document.adjustSize();
            else
                document.setTextWidth(width);
            return {qCeil(document.idealWidth()), qCeil(document.size().height())};
        }
        const QFontMetrics metrics(font);
        const auto wrapped = [&](int lineWidth) {
            return metrics.boundingRect(QRect(0, 0, lineWidth, 2000), Qt::TextWordWrap, text).size();
        };
        if (width >= 0)
            return wrapped(width);
        // Balance short paragraphs at the same font-relative measures as Qt's word-wrapped labels.
        const int measure = qMax(1, metrics.averageCharWidth()) * 80;
        auto size = wrapped(measure);
        if (size.height() < 4 * metrics.lineSpacing() && size.width() > measure / 2)
            size = wrapped(measure / 2);
        if (size.height() < 2 * metrics.lineSpacing() && size.width() > measure / 4)
            size = wrapped(measure / 4);
        return size;
    }
}

MessageDialog::MessageDialog(const QString &title, const QString &message, WindowDialogs::Owner parent)
    : QuickDialogWindow(sharedEditorQmlEngine(), parent), m_message(message) {
    setTitle(title);
    setModality(Qt::ApplicationModal);
    setMinimumWidth(320);
    resize(320, 120);
    setBodySource(QUrl(QStringLiteral("qrc:/ui/MessageForm.qml")),
                  {{"dialog", QVariant::fromValue(this)}, {"colors", dialogControlColors()},
                   {"controlFont", QGuiApplication::font()},
                   {"platformLayout", int(PlatformDialogButtonBox::platformLayout())}});
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &MessageDialog::refreshText);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            &MessageDialog::refreshText);
    refreshText();
}

void MessageDialog::setHeading(const QString &heading) {
    m_heading = heading;
    refreshText();
}

void MessageDialog::setMessage(const QString &message) {
    m_message = message;
    refreshText();
}

void MessageDialog::refreshText() {
    const auto colors = dialogControlColors();
    const auto ink = colors.value(QStringLiteral("text.primary")).value<QColor>();
    bodyItem()->setProperty("colors", colors);
    bodyItem()->setProperty("controlFont", QGuiApplication::font());
    bodyItem()->setProperty("heading", labelDescription(m_heading, headingFont(), ink));
    bodyItem()->setProperty("description", labelDescription(m_message, QGuiApplication::font(), ink));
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
    m_buttons.append({id, text});
    QMetaObject::invokeMethod(bodyItem(), "addCommand", Q_ARG(QString, text), Q_ARG(int, id),
                              Q_ARG(int, int(role)), Q_ARG(bool, accent));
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
    const auto available = screen()->availableGeometry().size();
    const auto font = QGuiApplication::font();
    const QFontMetrics metrics(font);
    int buttonsWidth = 24 + qMax(0, int(m_buttons.size()) - 1) * 12;
    for (const auto &button : m_buttons)
        buttonsWidth += metrics.size(Qt::TextShowMnemonic, button.second).width() + 24;
    const auto titleFont = headingFont();
    const QSize choice = m_checkBoxText.isEmpty() ? QSize(0, 0)
                                                   : bodyItem()->property("checkBoxSize").toSize();
    const int preferred = std::max({buttonsWidth, labelSize(m_heading, titleFont).width() + 24,
                                    labelSize(m_message, font).width() + 24, choice.width() + 24});
    const int maxWidth = qMax(minimumWidth(), qMin(maximumWidth(), available.width()));
    const int targetWidth = qBound(minimumWidth(), qMax(width(), preferred), maxWidth);
    // The window's minimum width can exceed the form's preferred measure. Preserve its
    // initial text height while allowing narrower screens to take additional lines.
    const int lineWidth = qMax(1, qMin(preferred, targetWidth) - 24);
    int height = qRound(rootObject()->property("titleBar").value<QQuickItem *>()->height());
    height += 12 + labelSize(m_heading, titleFont, lineWidth).height() +
              labelSize(m_message, font, lineWidth).height();
    if (!m_heading.isEmpty() && !m_message.isEmpty())
        height += 8;
    if (!m_checkBoxText.isEmpty())
        height += 12 + choice.height();
    else if (!m_message.isEmpty())
        height += bodyItem()->property("messageBottomMargin").toInt();
    if (!m_buttons.isEmpty())
        height += 12 + 52;
    resize(targetWidth, qMin(height, available.height()));
    rootObject()->setSize(size());
}

void MessageDialog::showEvent(QShowEvent *event) {
    fitContent();
    QuickDialogWindow::showEvent(event);
    QMetaObject::invokeMethod(bodyItem(), "prepareForShow");
}

void MessageDialog::choose(int buttonId) {
    m_choice = buttonId;
    const QPointer<MessageDialog> guard(this);
    if (close() && guard)
        emit buttonChosen(buttonId);
}

void MessageDialog::reject() {
    choose(-1);
}

void MessageDialog::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel)) {
        reject();
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !m_buttons.isEmpty()) {
        auto *focus = activeFocusItem();
        const QVariant command = focus ? focus->property("commandId") : QVariant{};
        choose(command.isValid() ? command.toInt() : m_buttons.first().first);
        event->accept();
        return;
    }
    QuickDialogWindow::keyPressEvent(event);
}

int MessageDialog::exec() {
    if (m_executing)
        return -1;
    m_executing = true;
    m_choice = -1;
    const WindowDialogs::DialogExecution execution(this);
    QEventLoop loop;
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    connect(this, &QWindow::visibleChanged, &loop, [&loop](bool visible) {
        if (!visible)
            loop.quit();
    });
    QPointer<MessageDialog> guard(this);
    show();
    if (guard && isVisible()) {
        requestActivate();
        loop.exec(QEventLoop::DialogExec);
    }
    if (!guard)
        return -1;
    m_executing = false;
    return m_choice;
}
