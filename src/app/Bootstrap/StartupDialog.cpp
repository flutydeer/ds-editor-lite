#include "StartupDialog.h"

#include <QBuffer>
#include <QEventLoop>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QPixmap>
#include <QPointer>
#include <QQuickItem>
#include <QScreen>
#include <QStringList>
#include <QtMath>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>

namespace {
    QUrl statusIcon(StartupDialog::Kind kind, qreal dpr) {
        QPlatformTheme::StandardPixmap standard;
        QString fallback;
        switch (kind) {
            case StartupDialog::Kind::Handoff:
                return {};
            case StartupDialog::Kind::Information:
                standard = QPlatformTheme::MessageBoxInformation;
                fallback = QStringLiteral("qrc:/startup/info.svg");
                break;
            case StartupDialog::Kind::Critical:
                standard = QPlatformTheme::MessageBoxCritical;
                fallback = QStringLiteral("qrc:/startup/error.svg");
                break;
            case StartupDialog::Kind::ConfirmWarning:
                standard = QPlatformTheme::MessageBoxWarning;
                fallback = QStringLiteral("qrc:/startup/warning.svg");
                break;
            default:
                return {};
        }
        if (const auto *theme = QGuiApplicationPrivate::platformTheme()) {
            const auto pixmap = theme->standardPixmap(standard, QSizeF(32, 32) * dpr);
            QByteArray encoded;
            QBuffer png(&encoded);
            if (!pixmap.isNull() && png.open(QIODevice::WriteOnly) && pixmap.save(&png, "PNG")) {
                return QUrl(QStringLiteral("data:image/png;base64,") +
                            QString::fromLatin1(encoded.toBase64()));
            }
        }
        return QUrl(fallback);
    }

    int noticeWidth(const QString &title, const QString &message, int available) {
        const QFontMetrics metrics(QGuiApplication::font());
        int messageWidth = 0;
        for (const auto &line : message.split(u'\n'))
            messageWidth = qMax(messageWidth, metrics.horizontalAdvance(line));

        // Match the message box's screen-relative line wrapping and title limits.
#ifdef Q_OS_MACOS
        const int softLimit = qMin(420, available / 2);
#else
        const int softLimit = qMin(500, available / 2);
#endif
        const int hardLimit = available <= 1024 ? available : qMin(1000, available - 480);
        const int preferred = qMin(messageWidth + 73, softLimit);
        return qMin(hardLimit, qMax(240, qMax(preferred, metrics.horizontalAdvance(title) + 50)));
    }
}

StartupDialog::StartupDialog(Kind kind, const QString &title, const QString &message, QWindow *owner)
    : m_kind(kind), m_message(message) {
    const bool handoff = kind == Kind::Handoff;
    setFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
    setTitle(title);
    if (owner) {
        setScreen(owner->screen());
        setTransientParent(owner);
    }
    if (!handoff)
        setModality(owner ? Qt::WindowModal : Qt::ApplicationModal);

    const auto available = screen()->availableGeometry();
    const auto actions = handoff ? QStringList{QObject::tr("Keep waiting"),
                                               QObject::tr("Cancel pending handoff"),
                                               QObject::tr("Copy diagnostics"),
                                               QObject::tr("End previous instance and retry")}
                                 : QStringList{};
    if (handoff) {
        const QFontMetricsF metrics(QGuiApplication::font());
        m_recoveryWidth = 22 + (int(actions.size()) - 1) * 6;
        for (const auto &label : actions)
            m_recoveryWidth += qMax(73, qCeil(metrics.horizontalAdvance(label)) + 9);
    }
    const auto initialWidth = handoff ? qMin(394, screen()->geometry().width() * 2 / 3)
                                      : noticeWidth(title, message, available.width());
    setMinimumWidth(qMin(240, initialWidth));
    resize(initialWidth, 96);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(this)},
                          {QStringLiteral("handoff"), handoff},
                          {QStringLiteral("confirmation"), kind == Kind::ConfirmWarning},
                          {QStringLiteral("icon"), statusIcon(kind, screen()->devicePixelRatio())},
                          {QStringLiteral("actionLabels"), actions}});
    setSource(QUrl(QStringLiteral("qrc:/startup/StartupDialog.qml")));
    if (auto *form = rootObject()) {
        fitHeight();
        connect(form, &QQuickItem::implicitHeightChanged, this, &StartupDialog::fitHeight);
        const auto ownerArea = owner ? owner->frameGeometry().intersected(available) : QRect{};
        const auto center = ownerArea.isEmpty() ? available.center() : ownerArea.center();
        setPosition(center - QPoint(width() / 2, height() / 2));
    }
}

void StartupDialog::fitHeight() {
    int height = qCeil(rootObject()->implicitHeight());
    // The handoff dialog uses the top-level size hint before it is shown.
    if (m_kind == Kind::Handoff && !isVisible())
        height = qMin(height, screen()->geometry().height() * 2 / 3);
    resize(width(), qMax(height, 64));
}

void StartupDialog::setMessage(const QString &message) {
    if (m_message == message)
        return;
    m_message = message;
    emit messageChanged();
}

void StartupDialog::setDetails(const QString &details) {
    if (m_details == details)
        return;
    m_details = details;
    emit detailsChanged();
}

void StartupDialog::setRecoveryActions(bool visible, bool canEndPrimary) {
    if (visible && width() < m_recoveryWidth)
        resize(m_recoveryWidth, height());
    if (visible == m_recoveryVisible && canEndPrimary == m_canEndPrimary)
        return;
    m_recoveryVisible = visible;
    m_canEndPrimary = canEndPrimary;
    emit recoveryChanged();
}

bool StartupDialog::exec() {
    if (status() != QQuickView::Ready || m_kind == Kind::Handoff || m_modalLoop)
        return false;
    m_accepted = false;
    QEventLoop loop;
    m_modalLoop = &loop;
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    const QPointer<StartupDialog> guard(this);
    show();
    if (guard && isVisible())
        loop.exec(QEventLoop::DialogExec);
    if (!guard)
        return false;
    m_modalLoop = nullptr;
    return m_accepted;
}

void StartupDialog::hideEvent(QHideEvent *event) {
    // QWindow delivers Hide after updating the native modal session.
    if (m_modalLoop)
        m_modalLoop->quit();
    QQuickView::hideEvent(event);
}

void StartupDialog::chooseHandoffAction(int index) {
    if (m_kind == Kind::Handoff && index >= int(HandoffAction::KeepWaiting) &&
        index <= int(HandoffAction::EndAndRetry))
        emit handoffAction(static_cast<HandoffAction>(index));
}

void StartupDialog::dismiss(bool accepted) {
    m_accepted = m_kind != Kind::Handoff && accepted;
    hide();
}
