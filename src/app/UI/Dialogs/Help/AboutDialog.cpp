#include "AboutDialog.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconSource.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/BuildInfo.h>
#include <lite/ProductMetadata.h>
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPalette>
#include <QQuickItem>
#include <QScreen>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextOption>
#include <QtGlobal>
#include <QtMath>
#include <QMCore/qmsystem.h>

AboutDialog::AboutDialog(WindowDialogs::Owner parent)
    : QuickDialogWindow(sharedEditorQmlEngine(), parent) {
    setModality(Qt::ApplicationModal);
    setTitle(QCoreApplication::translate("Application", "About %1")
                 .arg(QCoreApplication::applicationName()));
    setMinimumWidth(460);

    const auto controlFont = QGuiApplication::font();
    const auto html = QStringLiteral("<style>a { color: %1; }</style>")
                          .arg(QGuiApplication::palette().link().color().name()) + buildHtml();
    QTextDocument document;
    document.setDefaultFont(controlFont);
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

    const auto icon = QGuiApplication::windowIcon();
    const auto iconRequest = QSize(40, 40) * (screen()->logicalDotsPerInch() / QM::unitDpi());
    const auto iconSource = quickIconSource(icon, iconRequest, devicePixelRatio(), QIcon::Normal);
    const auto iconSize = iconSource.isEmpty() ? QSize(0, 0) : icon.actualSize(iconRequest);

    auto *form = setBodySource(QUrl(QStringLiteral("qrc:/ui/AboutForm.qml")),
                              {{"html", html},
                               {"links", links},
                               {"iconSource", QUrl(iconSource)},
                               {"iconSize", iconSize},
                               {"naturalWidth", qCeil(document.size().width())},
                               {"naturalHeight", qCeil(document.size().height())},
                               {"controlFont", controlFont},
                               {"colors", dialogControlColors()},
                               {"okText", tr("OK")},
                               {"platformLayout", int(PlatformDialogButtonBox::platformLayout())}});
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, form,
            [form] { form->setProperty("colors", dialogControlColors()); });
    fitContent();
}

void AboutDialog::fitContent() {
    const auto available = screen()->availableGeometry().size();
    const auto preferredWidth = qCeil(bodyItem()->implicitWidth());
    const int fittedWidth = qMax(minimumWidth(), qMin(preferredWidth, available.width()));
    rootObject()->setWidth(fittedWidth);
    const auto *titleBar = rootObject()->property("titleBar").value<QQuickItem *>();
    const int height = qCeil(titleBar->height() + bodyItem()->implicitHeight());
    resize(fittedWidth, qMin(height, available.height()));
    rootObject()->setSize(size());
}

void AboutDialog::showEvent(QShowEvent *event) {
    QuickDialogWindow::showEvent(event);
    QMetaObject::invokeMethod(bodyItem(), "prepareForShow");
}

void AboutDialog::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel)) {
        event->accept();
        close();
        return;
    }

    // A focused license link handles Return before the default button.
    event->ignore();
    QuickDialogWindow::keyPressEvent(event);
    const bool keypadEnter = event->key() == Qt::Key_Enter;
    if (!event->isAccepted() && (keypadEnter || event->key() == Qt::Key_Return) &&
        (!event->modifiers() || (keypadEnter && event->modifiers().testFlag(Qt::KeypadModifier)))) {
        event->accept();
        close();
    }
}

QString AboutDialog::buildHtml() const {
    const QString appName = QCoreApplication::applicationName();

    const QString copyrightInfo =
        QCoreApplication::translate("Application", "<p>Based on Qt version %1.<br>%2</p>")
            .arg(QStringLiteral(QT_VERSION_STR), QString::fromUtf8(LiteProductMetadata::Copyright));

    const QString buildInfo = QCoreApplication::translate("Application", "<h3>Build Information</h3>"
                                                                     "<p>"
                                                                     "Version: %1<br>"
                                                                     "Branch: %2<br>"
                                                                     "Commit: %3<br>"
                                                                     "Build date: %4<br>"
                                                                     "Toolchain: %5 %6 %7"
                                                                     "</p>")
                                  .arg(QCoreApplication::applicationVersion(),
                                       QStringLiteral(LITE_GIT_BRANCH),           //
                                       QStringLiteral(LITE_GIT_LAST_COMMIT_HASH), //
                                       QStringLiteral(LITE_BUILD_TIME),           //
                                       QStringLiteral(LITE_COMPILER_ARCH),        //
                                       QStringLiteral(LITE_COMPILER_ID),          //
                                       QStringLiteral(LITE_COMPILER_VERSION));

    const QString aboutInfo =
        QCoreApplication::translate(
            "Application", "<h3>About Application</h3>"
                           "<p>%1 is a cross-platform SVS editing application powered by "
                           "DiffSinger for virtual singer producers to make song compositions.</p>")
            .arg(appName);

    const QString licenseInfo =
        QCoreApplication::translate(
            "Application",
            "<h3>License</h3>"
            "<p>Licensed under the Apache License, Version 2.0.<br>"
            R"(You may obtain a copy of the License at %1.</p>)"
            "<p>This application is distributed "
            "<b>AS IS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND</b>, either express or "
            "implied.</p>")
            .arg(QStringLiteral(
                R"(<a href="https://www.apache.org/licenses/LICENSE-2.0">apache.org/licenses</a>)"));

    return QCoreApplication::translate("Application", "<h2>%1</h2>%2%3%4%5")
        .arg(appName, copyrightInfo, buildInfo, aboutInfo, licenseInfo);
}
