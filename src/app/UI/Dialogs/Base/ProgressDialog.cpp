#include "ProgressDialog.h"
#include "UI/Quick/TaskAppearance.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Utils/QuickWidgetOrigin.h>

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QQuickItem>
#include <QQuickWidget>

ProgressDialog::ProgressDialog(const bool cancellable, const bool canHide, WindowDialogs::Owner parent)
    : Dialog(parent), m_canHide(canHide), m_cancellable(cancellable) {
    setAttribute(Qt::WA_ShowWithoutActivating);
    setMinimumWidth(360);

    auto *progressView = createBodyView();
    auto *appearance = new TaskAppearance(*progressView);
    progressView->setInitialProperties({{"appearance", QVariant::fromValue(appearance)},
                                        {"indeterminate", true}, {"objectName", "taskProgressBar"}});
    progressView->setSource(QUrl(QStringLiteral("qrc:/ui/TaskProgressBar.qml")));
    progressView->setFocusPolicy(Qt::NoFocus);
    m_progressBar = progressView->rootObject();
    if (!m_progressBar)
        qFatal("The task progress bar could not be loaded");
    observeQuickWidgetOrigin(*progressView, *m_progressBar, [item = m_progressBar](QPointF pos) {
        item->setProperty("rootOrigin", pos);
    });
    progressView->setFixedHeight(qRound(m_progressBar->implicitHeight()));

    if (cancellable) {
        m_btnCancel = new Button(tr("Cancel"), this);
        setNegativeButton(m_btnCancel);
        connect(m_btnCancel, &Button::clicked, this, [this] { onCanceled(); });
    }
    if (canHide) {
        m_btnHide = new Button(tr("Hide"), this);
        setPositiveButton(m_btnHide);
        connect(m_btnHide, &Button::clicked, this, &ProgressDialog::accept);
    } else if (!cancellable) {
        setWindowFlags(windowFlags() & ~Qt::WindowCloseButtonHint);
    }

    const auto mainLayout = new QHBoxLayout;
    mainLayout->addWidget(progressView);
    mainLayout->setContentsMargins({});
    body()->setLayout(mainLayout);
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
    if (m_btnCancel)
        m_btnCancel->setEnabled(enabled);
}

void ProgressDialog::closeEvent(QCloseEvent *event) {
    if (m_canHide) {
        Dialog::closeEvent(event);
    } else if (m_cancellable) {
        onCanceled();
        event->ignore();
    } else {
        event->ignore();
    }
}

void ProgressDialog::onCanceled() {
    emit canceled();
}
