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
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/TaskProgressForm.qml")),
                               {{"appearance", QVariant::fromValue(new TaskAppearance(*this))}});
    m_progressBar = form->property("progressBar").value<QQuickItem *>();
    connect(bodyItem(), SIGNAL(chromeHeightChanged()), this, SLOT(fitHeight()));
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
        commands.append({Hide, tr("Hide"), QDialogButtonBox::AcceptRole});
    if (m_hasCancel)
        commands.append({Cancel, tr("Cancel"), QDialogButtonBox::RejectRole, false, m_cancellable});
    setCommands(commands);
}

void ProgressDialog::fitHeight() {
    const bool followSize = !m_requiredHeight || height() <= m_requiredHeight;
    m_requiredHeight = chromeHeight() + qCeil(m_progressBar->implicitHeight());
    setMinimumHeight(m_requiredHeight);
    if (followSize)
        resize(qMax(minimumWidth(), width()), m_requiredHeight);
}

void ProgressDialog::forceClose() {
    m_canHide = true;
    accept();
}

void ProgressDialog::setProgressRange(const double minimum, const double maximum) const {
    m_progressBar->setProperty("range", QPointF(minimum, maximum));
}

void ProgressDialog::setProgressValue(const double value) const {
    m_progressBar->setProperty("progressValue", value);
}

void ProgressDialog::setProgressIndeterminate(const bool indeterminate) const {
    m_progressBar->setProperty("indeterminate", indeterminate);
}

void ProgressDialog::setProgressStatus(const TaskGlobal::Status status) const {
    m_progressBar->setProperty("taskStatus", int(status));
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
