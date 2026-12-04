#include "AboutDialog.h"

#include <lite/BuildInfo.h>
#include <lite/ProductMetadata.h>

#include <lite/GUI/Controls/Button.h>

#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include <QApplication>
#include <QBuffer>
#include <QIcon>
#include <QQuickItem>
#include <QQuickWidget>
#include <QScreen>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextOption>
#include <QVBoxLayout>
#include <QtGlobal>
#include <QtMath>
#include <QMCore/qmsystem.h>

AboutDialog::AboutDialog(WindowDialogs::Owner parent) : Dialog(parent) {
    setWindowModality(Qt::ApplicationModal);
    const QString appName = qApp->applicationName();

    setWindowTitle(QApplication::translate("Application", "About %1").arg(appName));
    setMinimumWidth(460);

    const auto html = QStringLiteral("<style>a { color: %1; }</style>")
                          .arg(palette().link().color().name()) + buildHtml();
    QTextDocument document;
    document.setDefaultFont(font());
    document.setDocumentMargin(0);
    auto textOptions = document.defaultTextOption();
    textOptions.setWrapMode(QTextOption::WordWrap);
    document.setDefaultTextOption(textOptions);
    document.setHtml(html);
    document.adjustSize();

    QVariantList links;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto part = block.begin(); !part.atEnd(); ++part) {
            const auto fragment = part.fragment();
            const auto href = fragment.charFormat().anchorHref();
            if (!href.isEmpty()) {
                links.append(QVariantMap{{"start", fragment.position()},
                                         {"end", fragment.position() + fragment.length()},
                                         {"href", href}});
            }
        }
    }

    const auto icon = qApp->windowIcon();
    QUrl iconSource;
    QSizeF iconSize(0, 0);
    if (!icon.isNull()) {
        const double ratio = screen()->logicalDotsPerInch() / QM::unitDpi();
        const auto pixmap = icon.pixmap(QSize(40, 40) * ratio);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (pixmap.save(&buffer, "PNG")) {
            iconSource = QUrl(QStringLiteral("data:image/png;base64,") +
                              QString::fromLatin1(png.toBase64()));
            iconSize = pixmap.deviceIndependentSize();
        }
    }

    auto *view = createBodyView();
    enableQuickWidgetDirectTouch(*view);
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins({});
    layout->addWidget(view);
    view->setInitialProperties({{"html", html},
                                {"links", links},
                                {"iconSource", iconSource},
                                {"iconSize", iconSize},
                                {"naturalWidth", qCeil(document.size().width())},
                                {"naturalHeight", qCeil(document.size().height())},
                                {"controlFont", font()},
                                {"colors", dialogColors()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/AboutForm.qml")));
    if (auto *root = view->rootObject()) {
        observeQuickWidgetOrigin(
            *view, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
        connect(this, &Dialog::dialogColorsChanged, root,
                [this, root] { root->setProperty("colors", dialogColors()); });
    }

    auto *okButton = new Button(tr("OK"));
    setPositiveButton(okButton);
    connect(okButton, &Button::clicked, this, &QDialog::accept);
}

QString AboutDialog::buildHtml() const {
    const QString appName = qApp->applicationName();

    const QString copyrightInfo =
        QApplication::translate("Application", "<p>Based on Qt version %1.<br>%2</p>")
            .arg(QStringLiteral(QT_VERSION_STR), QString::fromUtf8(LiteProductMetadata::Copyright));

    const QString buildInfo = QApplication::translate("Application", "<h3>Build Information</h3>"
                                                                     "<p>"
                                                                     "Version: %1<br>"
                                                                     "Branch: %2<br>"
                                                                     "Commit: %3<br>"
                                                                     "Build date: %4<br>"
                                                                     "Toolchain: %5 %6 %7"
                                                                     "</p>")
                                  .arg(QApplication::applicationVersion(),
                                       QStringLiteral(LITE_GIT_BRANCH),           //
                                       QStringLiteral(LITE_GIT_LAST_COMMIT_HASH), //
                                       QStringLiteral(LITE_BUILD_TIME),           //
                                       QStringLiteral(LITE_COMPILER_ARCH),        //
                                       QStringLiteral(LITE_COMPILER_ID),          //
                                       QStringLiteral(LITE_COMPILER_VERSION));

    const QString aboutInfo =
        QApplication::translate(
            "Application", "<h3>About Application</h3>"
                           "<p>%1 is a cross-platform SVS editing application powered by "
                           "DiffSinger for virtual singer producers to make song compositions.</p>")
            .arg(appName);

    const QString licenseInfo =
        QApplication::translate(
            "Application",
            "<h3>License</h3>"
            "<p>Licensed under the Apache License, Version 2.0.<br>"
            R"(You may obtain a copy of the License at %1.</p>)"
            "<p>This application is distributed "
            "<b>AS IS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND</b>, either express or "
            "implied.</p>")
            .arg(QStringLiteral(
                R"(<a href="https://www.apache.org/licenses/LICENSE-2.0">apache.org/licenses</a>)"));

    return QApplication::translate("Application", "<h2>%1</h2>%2%3%4%5")
        .arg(appName, copyrightInfo, buildInfo, aboutInfo, licenseInfo);
}
