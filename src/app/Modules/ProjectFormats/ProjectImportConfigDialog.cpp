#include "ProjectImportConfigDialog.h"

#include "Modules/ProjectConverters/MidiConfigPage.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQuickItem>
#include <QScreen>
#include <QtMath>

namespace {
    constexpr QMargins formMargins(21, 21, 21, 9);
}

ProjectImportConfigDialog::ProjectImportConfigDialog(WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::Project, parent) {
}

ProjectImportConfigDialog::ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent)
    : QuickFormDialog(parent), m_variant(variant) {
    setProjectModal();
    setFormMargins(formMargins);
    setMinimumWidth(320);

    const auto ok = variant == Variant::BatchMidi
                        ? QCoreApplication::translate("MidiBatchImportDialog", "OK")
                        : tr("OK");
    const auto cancel = variant == Variant::BatchMidi
                            ? QCoreApplication::translate("MidiBatchImportDialog", "Cancel")
                            : tr("Cancel");
    setCommands({{Accepted, ok, QDialogButtonBox::AcceptRole, true},
                 {Rejected, cancel, QDialogButtonBox::RejectRole}});
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int command) {
        if (command == Accepted)
            accept();
        else
            reject();
    });
}

ProjectImportConfigDialog::~ProjectImportConfigDialog() {
    setFormSource({});
}

void ProjectImportConfigDialog::setPage(ProjectImportConfigPage *page, const QSize &requestedSize) {
    if (m_page == page)
        return;
    const bool firstPage = !m_page;
    if (!firstPage) {
        setFormSource({});
        delete m_page;
    }
    m_page = page;
    if (!page)
        return;
    page->setParent(this);
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/ProjectImportForm.qml")),
                               {{"controller", QVariant::fromValue(page)},
                                {"midi", qobject_cast<MidiConfigPage *>(page) != nullptr},
                                {"batch", m_variant == Variant::BatchMidi},
                                {"controlFont", QGuiApplication::font()},
                                {"colors", dialogColors()},
                                {"rootOrigin", QPointF{}}});
    connect(this, &QuickFormDialog::dialogColorsChanged, form,
            [this, form] { form->setProperty("colors", dialogColors()); });
    const auto formWidth = qCeil(form->property("minimumWidth").toReal());
    const auto formHeight = qCeil(form->property("minimumHeight").toReal());
    const int sideMargins = formMargins.left() + formMargins.right();
    const int chrome = chromeHeight();
    setMinimumSize({qMax(320, formWidth + sideMargins), formHeight + chrome});
    if (firstPage) {
        const auto frame = frameMargins();
        const QSize available = screen()->availableGeometry().size()
            - QSize(frame.left() + frame.right(), frame.top() + frame.bottom());
        if (requestedSize.isValid()) {
            const int preferredHeight = qCeil(form->property("preferredMinimumHeight").toReal()) + chrome;
            resize(requestedSize.expandedTo({0, preferredHeight}).boundedTo(available)
                       .expandedTo(minimumSize()));
            return;
        }
        const QSize preferred(qCeil(form->implicitWidth()) + sideMargins,
                              qCeil(form->implicitHeight()) + chrome);
        const auto display = screen()->geometry().size();
        const QSize initialLimit(display.width() * 2 / 3, display.height() * 2 / 3);
        resize(preferred.boundedTo(initialLimit).boundedTo(available).expandedTo(minimumSize()));
    }
}

ProjectImportConfigPage *ProjectImportConfigDialog::page() const {
    return m_page;
}
