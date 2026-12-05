#include "TimelineMarkerDialog.h"

#include <QQuickItem>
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
    fitToForm();
    setMinimumHeight(height());
}

void TimelineMarkerDialog::accept() {
    bool valid = false;
    if (QMetaObject::invokeMethod(formItem(), "finishEditing", qReturnArg(valid)) && valid)
        OKCancelDialog::accept();
}
