#include "ProgressDialog.h"
#include "UI/Quick/TaskAppearance.h"

#include <QQuickItem>

namespace {
    enum Action { Hide, Cancel };
}

ProgressDialog::ProgressDialog(const bool cancellable, const bool canHide, WindowDialogs::Owner parent)
    : QuickFormDialog(parent), m_canHide(canHide), m_hasCancel(cancellable), m_cancellable(cancellable) {
    setShowWithoutActivating();
    setMinimumWidth(360);
    if (!canHide && !cancellable)
        setFlag(Qt::WindowCloseButtonHint, false);
    updateCommands();
    setFormSource(QUrl(QStringLiteral("qrc:/ui/TaskProgressForm.qml")),
                  {{"dialog", QVariant::fromValue(this)},
                   {"appearance", QVariant::fromValue(new TaskAppearance(*this))}});
    connect(this, &QuickFormDialog::formMetricsChanged, this, &ProgressDialog::fitHeight);
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int action) {
        if (action == Hide)
            accept();
        else if (m_cancellable)
            onCanceled();
    });
    fitHeight();
}

void ProgressDialog::updateCommands() {
    QList<Command> commands;
    if (m_canHide)
        commands.append({Hide, tr("Hide"), QPlatformDialogHelper::AcceptRole});
    if (m_hasCancel)
        commands.append({Cancel, tr("Cancel"), QPlatformDialogHelper::RejectRole, false, m_cancellable});
    setCommands(commands);
}

void ProgressDialog::fitHeight() {
    const bool followSize = !m_requiredHeight || height() <= m_requiredHeight;
    m_requiredHeight = chromeHeight() + qCeil(formItem()->implicitHeight());
    setMinimumHeight(m_requiredHeight);
    if (followSize)
        resize(qMax(minimumWidth(), width()), m_requiredHeight);
}

void ProgressDialog::forceClose() {
    m_canHide = true;
    accept();
}

void ProgressDialog::setProgress(double minimum, double maximum, double value, bool indeterminate,
                                 TaskGlobal::Status status) {
    const QPointF range(minimum, maximum);
    if (m_range == range && m_progress == value && m_indeterminate == indeterminate &&
        m_status == status)
        return;
    m_range = range;
    m_progress = value;
    m_indeterminate = indeterminate;
    m_status = status;
    emit progressChanged();
}

void ProgressDialog::setProgressIndeterminate(bool indeterminate) {
    if (m_indeterminate == indeterminate)
        return;
    m_indeterminate = indeterminate;
    emit progressChanged();
}

void ProgressDialog::setCancellationEnabled(const bool enabled) {
    m_cancellable = enabled;
    updateCommands();
}

void ProgressDialog::reject() {
    if (m_canHide)
        QuickFormDialog::reject();
    else if (m_cancellable)
        onCanceled();
}

void ProgressDialog::onCanceled() {
    emit canceled();
}
