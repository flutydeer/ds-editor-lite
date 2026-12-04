#include "ProjectImportConfigDialog.h"

#include "Modules/ProjectConverters/MidiConfigPage.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickWidget>
#include <QVBoxLayout>
#include <QtMath>

ProjectImportConfigDialog::ProjectImportConfigDialog(WindowDialogs::Owner parent)
    : ProjectImportConfigDialog(Variant::Project, parent) {
}

ProjectImportConfigDialog::ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent)
    : Dialog(parent), m_variant(variant), m_view(createBodyView()) {
    auto *layout = new QVBoxLayout(body());
    layout->addWidget(m_view);
    m_view->setObjectName(QStringLiteral("projectImportForm"));
    enableQuickWidgetDirectTouch(*m_view);
    installEditorQuickIcons(*m_view->engine());

    if (variant == Variant::MidiConverter)
        return;
    setProjectModal();

    const bool batch = variant == Variant::BatchMidi;
    auto *ok = new AccentButton(batch ? QCoreApplication::translate("MidiBatchImportDialog", "OK")
                                      : QCoreApplication::translate("ProjectImportConfigDialog", "OK"));
    auto *cancel = new Button(batch ? QCoreApplication::translate("MidiBatchImportDialog", "Cancel")
                                    : QCoreApplication::translate("ProjectImportConfigDialog", "Cancel"));
    setPositiveButton(ok);
    setNegativeButton(cancel);
    connect(ok, &Button::clicked, this, &Dialog::accept);
    connect(cancel, &Button::clicked, this, &Dialog::reject);
}

ProjectImportConfigDialog::~ProjectImportConfigDialog() {
    m_view->setSource({});
}

void ProjectImportConfigDialog::setPage(ProjectImportConfigPage *page) {
    if (m_page == page)
        return;
    m_view->setSource({});
    delete m_page;
    m_page = page;
    if (!m_page)
        return;
    m_page->setParent(m_view);
    const auto colors = [this] {
        auto result = dialogColors();
        const auto *theme = ThemeManager::instance();
        for (const auto *key : {"border.default", "border.subtle", "selection.fill",
                                "selection.hoverFill", "surface.raised"}) {
            const auto token = QString::fromLatin1(key);
            result.insert(token, theme->semanticColor(token));
        }
        return result;
    };
    const auto *layout = body()->layout();
    m_view->setInitialProperties(
        {{"controller", QVariant::fromValue(m_page)},
         {"midi", qobject_cast<MidiConfigPage *>(m_page) != nullptr},
         {"batch", m_variant == Variant::BatchMidi},
         {"controlFont", font()},
         {"colors", colors()},
         {"controlSpacing", layout->spacing()},
         {"sectionInset", layout->contentsMargins().left()}});
    m_view->setSource(QUrl(QStringLiteral("qrc:/ui/ProjectImportForm.qml")));
    if (auto *root = m_view->rootObject()) {
        observeQuickWidgetOrigin(
            *m_view, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
        connect(this, &Dialog::dialogColorsChanged, root,
                [root, colors] { root->setProperty("colors", colors()); });
        m_view->setMinimumSize(qCeil(root->property("minimumWidth").toReal()),
                               qCeil(root->property("minimumHeight").toReal()));
    }
}

ProjectImportConfigPage *ProjectImportConfigDialog::page() const {
    return m_page;
}
