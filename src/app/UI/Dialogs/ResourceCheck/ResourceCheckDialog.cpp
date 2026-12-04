#include "ResourceCheckDialog.h"

#include "AudioResourcePage.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QQuickItem>
#include <QQuickWidget>
#include <QVBoxLayout>

ResourceCheckDialog::ResourceCheckDialog(const QList<int> &missingClipIds,
                                         const QList<int> &unconfirmedClipIds, WindowDialogs::Owner parent)
    : Dialog(parent) {
    setWindowTitle(tr("Check Project Resources"));
    setTitle(tr("Some resources are missing"));
    setMessage(tr("The following resources could not be found on this device. You can relink "
                  "them now, or close this dialog and relink from the clip context menu later."));
    setMinimumSize(720, 400);
    setWindowModality(Qt::WindowModal);

    auto *view = createBodyView();
    view->setObjectName(QStringLiteral("audioResourceView"));
    view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    enableQuickWidgetDirectTouch(*view);
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins({});
    layout->addWidget(view);
    auto *page = new AudioResourcePage(missingClipIds, unconfirmedClipIds, view);
    const auto colors = [this] {
        auto result = dialogColors();
        for (const auto *name : {"surface.raised", "border.subtle", "selection.fill",
                                 "selection.hoverFill"}) {
            const auto token = QString::fromLatin1(name);
            result.insert(token, ThemeManager::instance()->semanticColor(token));
        }
        return result;
    };
    view->setInitialProperties({{"controller", QVariant::fromValue(page)},
                                {"colors", colors()},
                                {"controlFont", font()},
                                {"spacing", layout->spacing()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/AudioResourceTable.qml")));
    if (auto *root = view->rootObject()) {
        observeQuickWidgetOrigin(
            *view, *root, [root](QPointF origin) { root->setProperty("windowOrigin", origin); });
        connect(this, &Dialog::dialogColorsChanged, root,
                [root, colors] { root->setProperty("colors", colors()); });
    }

    const auto btnClose = new AccentButton(tr("Close"));
    connect(btnClose, &Button::clicked, this, &Dialog::accept);
    setPositiveButton(btnClose, QDialogButtonBox::RejectRole);
}
