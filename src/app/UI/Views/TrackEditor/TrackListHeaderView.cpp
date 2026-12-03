#include "TrackListHeaderView.h"

#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <QAction>
#include <QEvent>
#include <QQuickItem>

TrackListHeaderView::TrackListHeaderView(QWidget *parent)
    : QQuickWidget(parent), m_add(new QAction(this)), m_options(new QAction(this)),
      m_time(new QAction(this)), m_tempo(new QAction(this)), m_signature(new QAction(this)),
      m_hint(new ToolTipFilter(this)) {
    setObjectName(QStringLiteral("trackListHeaderView"));
    setFixedHeight(TracksEditorGlobal::trackViewHeaderHeight);
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setClearColor(Qt::transparent);
    installEditorQuickIcons(*engine());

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

    setInitialProperties({
        {"colors", colors()}, {"controlFont", font()},
        {"newTrack", QVariant::fromValue(m_add)}, {"options", QVariant::fromValue(m_options)},
        {"timeLane", QVariant::fromValue(m_time)}, {"tempoLane", QVariant::fromValue(m_tempo)},
        {"signatureLane", QVariant::fromValue(m_signature)}
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/TrackListHeader.qml")));
    if (auto *strip = rootObject()) {
        addEmbeddedQuickWidgetBackground(*this, *strip, [strip](QPointF p) {
            strip->setProperty("windowOrigin", p);
        });
        connect(strip, SIGNAL(hintRequested(QString)), this, SLOT(showHint(QString)));
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        if (auto *strip = rootObject())
            strip->setProperty("colors", colors());
    });
}

QVariantMap TrackListHeaderView::colors() const {
    const auto *theme = ThemeManager::instance();
    QVariantMap result;
    for (const auto *key : {"editor.trackListHeader", "accent.subtle", "accent.muted", "surface.popup",
                            "control.border.default", "control.fill.hover", "text.primary"})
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

void TrackListHeaderView::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        updateLabels();
    if (event->type() == QEvent::FontChange && rootObject())
        rootObject()->setProperty("controlFont", font());
}

void TrackListHeaderView::showHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true);
    }
}

void TrackListHeaderView::hideEvent(QHideEvent *event) {
    m_hint->setHovered(false);
    QQuickWidget::hideEvent(event);
}
