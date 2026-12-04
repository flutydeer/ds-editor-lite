#include "TrackListHeaderView.h"

#include "Controller/TrackController.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <QAction>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>

TrackListHeaderView::TrackListHeaderView(QObject *parent)
    : QObject(parent), m_add(new QAction(this)), m_options(new QAction(this)),
      m_time(new QAction(this)), m_tempo(new QAction(this)), m_signature(new QAction(this)) {
    setObjectName(QStringLiteral("trackListHeaderView"));
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);

    m_time->setObjectName(QStringLiteral("actionTimeLane"));
    m_tempo->setObjectName(QStringLiteral("actionTempoLane"));
    m_signature->setObjectName(QStringLiteral("actionTimeSignatureLane"));
    for (auto *action : {m_time, m_tempo, m_signature})
        action->setCheckable(true);
    m_tempo->setChecked(true);
    m_signature->setChecked(true);
    connect(m_add, &QAction::triggered, trackController, &TrackController::onNewTrack);
    connect(m_time, &QAction::toggled, this, &TrackListHeaderView::timeLaneToggled);
    connect(m_tempo, &QAction::toggled, this, &TrackListHeaderView::tempoLaneToggled);
    connect(m_signature, &QAction::toggled, this, &TrackListHeaderView::timeSignatureLaneToggled);
    updateLabels();

    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/TrackListHeader.qml")));
    m_root = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"colors", colors()}, {"controlFont", QGuiApplication::font()},
        {"newTrack", QVariant::fromValue(m_add)}, {"options", QVariant::fromValue(m_options)},
        {"timeLane", QVariant::fromValue(m_time)}, {"tempoLane", QVariant::fromValue(m_tempo)},
        {"signatureLane", QVariant::fromValue(m_signature)}
    }));
    if (!m_root)
        qFatal("%s", qPrintable(component.errorString()));
    m_root->setParent(this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TrackListHeaderView::refreshStyle);
    connect(&engine, &EditorQmlEngine::languageChanged, this, &TrackListHeaderView::updateLabels);
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this,
            &TrackListHeaderView::refreshStyle);
}

TrackListHeaderView::~TrackListHeaderView() {
    delete m_root;
}

QVariantMap TrackListHeaderView::colors() const {
    const auto *theme = ThemeManager::instance();
    QVariantMap result;
    for (const auto *key : {"editor.trackListHeader", "accent.subtle", "accent.muted", "surface.popup",
                            "control.border.default", "control.fill.hover", "text.primary",
                            "tooltip.background", "tooltip.border", "tooltip.text"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    result.insert(QStringLiteral("icon"), IconUtils::defaultActionPalette().normal);
    return result;
}

void TrackListHeaderView::updateLabels() {
    m_add->setText(tr("New Track"));
    m_options->setText(tr("Lane Visibility"));
    m_time->setText(tr("Time (s) Track"));
    m_tempo->setText(tr("Tempo Track"));
    m_signature->setText(tr("Time Signature Track"));
}

bool TrackListHeaderView::tempoLaneVisible() const { return m_tempo->isChecked(); }
bool TrackListHeaderView::timeSignatureLaneVisible() const { return m_signature->isChecked(); }
bool TrackListHeaderView::timeLaneVisible() const { return m_time->isChecked(); }

void TrackListHeaderView::refreshStyle() {
    m_root->setProperty("colors", colors());
    m_root->setProperty("controlFont", QGuiApplication::font());
}
