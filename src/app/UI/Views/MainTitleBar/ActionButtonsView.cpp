#include "ActionButtonsView.h"

#include <lite/History/HistoryManager.h>
#include "Controller/UndoRedoController.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <QEvent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>

namespace {
    class ActionIcons final : public QQuickImageProvider {
    public:
        ActionIcons() : QQuickImageProvider(Pixmap) {
        }

        QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
            const auto parts = id.split(QLatin1Char('/'));
            if (parts.size() != 3)
                return {};
            const auto tint = QColor::fromString(QLatin1Char('#') + parts.at(1));
            const auto dpr = parts.at(2).toDouble();
            if (!tint.isValid() || dpr <= 0.0)
                return {};
            const QSize logicalSize(16, 16);
            const auto icon = IconUtils::createTintedSvgIcon(
                QStringLiteral(":/svg/icons/%1.svg").arg(parts.front()), logicalSize, tint, tint);
            auto pixmap = icon.pixmap(logicalSize, dpr);
            if (size)
                *size = pixmap.size();
            pixmap.setDevicePixelRatio(1);
            return pixmap;
        }
    };
}

ActionButtonsView::ActionButtonsView(QWidget *parent)
    : QQuickWidget(parent), m_hint(new ToolTipFilter(this)) {
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    engine()->addImageProvider(QStringLiteral("document-icons"), new ActionIcons);
    m_undoActionName = historyManager->undoActionName();
    m_redoActionName = historyManager->redoActionName();
    auto properties = colors();
    properties.insert(labels());
    properties.insert("canUndo", historyManager->canUndo());
    properties.insert("canRedo", historyManager->canRedo());
    setInitialProperties(properties);
    setSource(QUrl(QStringLiteral("qrc:/ui/DocumentActions.qml")));
    if (auto *strip = rootObject()) {
        addQuickWidgetBackground(*this, *strip,
                                 [strip](QPointF p) { strip->setProperty("windowOrigin", p); });
        const auto sizeToButtons = [this, strip] {
            setFixedWidth(qRound(strip->implicitWidth()));
            setMinimumHeight(qRound(strip->implicitHeight()));
        };
        connect(strip, &QQuickItem::implicitWidthChanged, this, sizeToButtons);
        connect(strip, &QQuickItem::implicitHeightChanged, this, sizeToButtons);
        sizeToButtons();
        connect(strip, SIGNAL(saveRequested()), this, SIGNAL(saveTriggered()));
        connect(strip, SIGNAL(undoRequested()), this, SIGNAL(undoTriggered()));
        connect(strip, SIGNAL(redoRequested()), this, SIGNAL(redoTriggered()));
        connect(strip, SIGNAL(hintRequested(QString)), this, SLOT(showHint(QString)));
    }
    connect(this, &ActionButtonsView::undoTriggered, undoRedoController,
            &UndoRedoController::requestUndo);
    connect(this, &ActionButtonsView::redoTriggered, undoRedoController,
            &UndoRedoController::requestRedo);
    connect(historyManager, &HistoryManager::undoRedoChanged, this,
            &ActionButtonsView::onUndoRedoChanged);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { updateProperties(colors()); });
}

QVariantMap ActionButtonsView::colors() const {
    const auto palette = IconUtils::defaultActionPalette();
    const auto *theme = ThemeManager::instance();
    return {
        {"iconColor",         palette.normal                                       },
        {"disabledIconColor", palette.disabled                                     },
        {"hoverColor",        theme->semanticColor(QStringLiteral("accent.subtle"))},
        {"pressedColor",      theme->semanticColor(QStringLiteral("accent.muted")) }
    };
}

QVariantMap ActionButtonsView::labels() const {
    const auto actionLabel = [](const QString &verb, const QString &name) {
        return name.isEmpty() ? verb : verb + QLatin1Char(' ') + name;
    };
    return {
        {"saveLabel", tr("Save Project")},
        {"undoLabel", actionLabel(tr("Undo"), m_undoActionName)},
        {"redoLabel", actionLabel(tr("Redo"), m_redoActionName)}
    };
}

void ActionButtonsView::updateProperties(const QVariantMap &properties) {
    if (auto *strip = rootObject()) {
        for (auto it = properties.cbegin(); it != properties.cend(); ++it)
            strip->setProperty(it.key().toLatin1().constData(), it.value());
    }
}

void ActionButtonsView::onUndoRedoChanged(bool canUndo, const QString &undoActionName, bool canRedo,
                                          const QString &redoActionName) {
    m_undoActionName = undoActionName;
    m_redoActionName = redoActionName;
    auto properties = labels();
    properties.insert("canUndo", canUndo);
    properties.insert("canRedo", canRedo);
    updateProperties(properties);
}

void ActionButtonsView::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_undoActionName = historyManager->undoActionName();
        m_redoActionName = historyManager->redoActionName();
        updateProperties(labels());
    }
}

void ActionButtonsView::showHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true);
    }
}

void ActionButtonsView::hideEvent(QHideEvent *event) {
    m_hint->setHovered(false);
    QQuickWidget::hideEvent(event);
}
