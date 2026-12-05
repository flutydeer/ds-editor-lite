#include "TimelineMarkerDialog.h"

#include <QQuickItem>
#include <QScreen>
#include <QtMath>
#include <utility>

TimelineMarkerDialog::TimelineMarkerDialog(TimelineMarkerEditor::Kind kind, const QString &title,
                                           const QString &description, WindowDialogs::Owner parent,
                                           std::function<qint64()> now)
    : OKCancelDialog(parent), m_editor(new TimelineMarkerEditor(kind, this, std::move(now))) {
    setTitle(title);
    setHeading(title);
    setDescription(description);
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/TimelineMarkerForm.qml")),
                               {{"editor", QVariant::fromValue(m_editor)}, {"popup", false}});
    connect(form, SIGNAL(numberAccepted()), this, SLOT(accept()));
    connect(form, &QQuickItem::implicitWidthChanged, this, [this] {
        if (isVisible())
            growToFormWidth();
    }, Qt::QueuedConnection);
    fitToForm();
    setMinimumHeight(height());
}

void TimelineMarkerDialog::showEvent(QShowEvent *event) {
    growToFormWidth();
    OKCancelDialog::showEvent(event);
}

void TimelineMarkerDialog::growToFormWidth() {
    const auto *form = formItem();
    const int requested = width() + qCeil(form->implicitWidth() - form->width());
    const auto *display = screen();
    const int fitted = display ? qMin(requested, display->availableGeometry().width()) : requested;
    if (fitted > width())
        resize(fitted, height());
}

void TimelineMarkerDialog::accept() {
    bool valid = false;
    if (QMetaObject::invokeMethod(formItem(), "finishEditing", qReturnArg(valid)) && valid)
        OKCancelDialog::accept();
}
