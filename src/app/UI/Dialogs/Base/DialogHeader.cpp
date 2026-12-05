#include "DialogHeader.h"

#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QLabel>
#include <QQuickItem>
#include <QTextDocument>
#include <QVariantMap>
#include <cmath>

namespace {
    constexpr int inset = 12;
    constexpr int spacing = 8;
}

DialogHeader::DialogHeader(QWidget *parent) : QQuickWidget(&sharedEditorQmlEngine(), parent) {
    setFocusPolicy(Qt::NoFocus);
    QSizePolicy sizing(QSizePolicy::Preferred, QSizePolicy::Preferred);
    sizing.setHeightForWidth(true);
    setSizePolicy(sizing);
    registerScreenControls();
    setResizeMode(SizeRootObjectToView);
    setSource(QUrl(QStringLiteral("qrc:/ui/DialogHeader.qml")));
    if (!rootObject())
        qFatal("The dialog heading could not be loaded");
    addQuickWidgetBackground(*this, *rootObject(), [this](QPointF origin) {
        rootObject()->setProperty("windowOrigin", origin);
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &DialogHeader::refresh);
    refresh();
}

void DialogHeader::setTitle(const QString &text) {
    m_title.emplace().text = text;
    refresh();
}

void DialogHeader::setMessage(const QString &text) {
    m_message.emplace().text = text;
    refresh();
}

QString DialogHeader::message() const {
    return m_message ? m_message->text : QString();
}

void DialogHeader::styleLabel(std::optional<Label> &label, const char *name, const char *property) {
    if (!label)
        return;
    // Resolve the stylesheet selector and Qt's preferred word-wrapped size
    // without retaining a second visual control in the window.
    QLabel styleProbe(this);
    styleProbe.setObjectName(QString::fromLatin1(name));
    styleProbe.setWordWrap(true);
    styleProbe.setText(label->text);
    styleProbe.ensurePolished();
    label->font = styleProbe.font();
    label->preferred = styleProbe.sizeHint();
    label->minimum = styleProbe.minimumSizeHint();
    label->rich = Qt::mightBeRichText(label->text);
    rootObject()->setProperty(
        property,
        QVariantMap{
            {"text",      label->text                                                      },
            {"font",      label->font                                                      },
            {"rich",      label->rich                                                      },
            {"alignment", int(label->text.isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft)},
            {"ink",       styleProbe.palette().color(styleProbe.foregroundRole())          }
    });
}

void DialogHeader::refresh() {
    if (!rootObject())
        return;
    auto *owner = window();
    owner->ensurePolished();
    rootObject()->setProperty("surface", owner->palette().color(owner->backgroundRole()));
    styleLabel(m_title, "DialogTitleLabel", "heading");
    styleLabel(m_message, "DialogMessageLabel", "description");
    updateGeometry();
}

QSize DialogHeader::combinedSize(bool minimum) const {
    const QSize title = m_title ? (minimum ? m_title->minimum : m_title->preferred) : QSize(0, 0);
    const QSize message =
        m_message ? (minimum ? m_message->minimum : m_message->preferred) : QSize(0, 0);
    return {2 * inset + qMax(title.width(), message.width()),
            inset + title.height() + message.height() + (m_title && m_message ? spacing : 0)};
}

QSize DialogHeader::sizeHint() const {
    return combinedSize(false);
}

QSize DialogHeader::minimumSizeHint() const {
    return combinedSize(true);
}

int DialogHeader::heightForWidth(int width) const {
    const int available = qMax(0, width - 2 * inset);
    const auto textHeight = [available](const std::optional<Label> &label) {
        if (!label)
            return 0;
        if (label->rich) {
            QTextDocument document;
            document.setDocumentMargin(0);
            document.setDefaultFont(label->font);
            document.setHtml(label->text);
            document.setTextWidth(available);
            return int(std::ceil(document.size().height()));
        }
        return QFontMetrics(label->font)
            .boundingRect(QRect(0, 0, available, 2000), Qt::TextWordWrap, label->text)
            .height();
    };
    return inset + textHeight(m_title) + textHeight(m_message) +
           (m_title && m_message ? spacing : 0);
}

void DialogHeader::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange ||
        event->type() == QEvent::PaletteChange)
        refresh();
}
