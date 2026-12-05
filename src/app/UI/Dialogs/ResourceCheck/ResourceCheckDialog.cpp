#include "ResourceCheckDialog.h"

#include "AudioResourcePage.h"
#include <lite/Support/ObjectContext.h>

#include <QGuiApplication>
#include <QQuickItem>
#include <QtMath>

ResourceCheckDialog::ResourceCheckDialog(const QList<int> &missingClipIds,
                                         const QList<int> &unconfirmedClipIds,
                                         WindowDialogs::Owner owner)
    : QuickFormDialog(owner) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    setTitle(tr("Check Project Resources"));
    setHeading(tr("Some resources are missing"));
    setDescription(tr("The following resources could not be found on this device. You can relink "
                      "them now, or close this dialog and relink from the clip context menu later."));
    setMinimumSize(QSize(720, 400));
    resize(minimumSize());
    setModality(Qt::WindowModal);
    setFormMargins(QMargins(12, 12, 12, 0));
    setCommands({{Accepted, tr("Close"), QDialogButtonBox::RejectRole, true}});
    connect(this, &QuickFormDialog::commandTriggered, this, &QuickFormDialog::accept);

    auto *page = new AudioResourcePage(missingClipIds, unconfirmedClipIds, this);
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/AudioResourceTable.qml")),
                               {{"controller", QVariant::fromValue(page)},
                                {"colors", dialogColors()},
                                {"controlFont", QGuiApplication::font()},
                                {"rootOrigin", QPointF{}}});
    connect(this, &QuickFormDialog::dialogColorsChanged, form,
            [this, form] { form->setProperty("colors", dialogColors()); });
    resize(QSize(720, qCeil(form->implicitHeight()) + chromeHeight()).expandedTo(minimumSize()));
}
