#include "TrackListView.h"

#include "TrackSidebarGrip.h"
#include "TrackSeparatorItem.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QWheelEvent>

namespace {
    void registerTrackItems() {
        qmlRegisterType<TrackSidebarGrip>("DsEditor.Tracks", 1, 0, "TrackSidebarGrip");
        qmlRegisterType<TrackSidebarPreview>("DsEditor.Tracks", 1, 0, "TrackSidebarPreview");
        qmlRegisterType<TrackSeparatorItem>("DsEditor.Tracks", 1, 0, "TrackSeparatorItem");
        qmlRegisterUncreatableType<TrackListModel>("DsEditor.Tracks", 1, 0, "TrackListModel",
                                                   "Provided by the active project");
        qmlRegisterUncreatableType<TrackControlView>("DsEditor.Tracks", 1, 0, "TrackControl",
                                                     "Provided by the arrangement");
    }
}
Q_COREAPP_STARTUP_FUNCTION(registerTrackItems)

TrackListView::TrackListView(QObject *parent)
    : QObject(parent), m_model(new TrackListModel(this)),
      m_context(SingletonRegistry::current()) {
    setObjectName(QStringLiteral("TrackListWidget"));
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/TrackSidebar.qml")));
    m_root = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"tracks",      QVariant::fromValue(m_model)},
        {"presentation", QVariant::fromValue(this)},
        {"controlFont", QGuiApplication::font()},
        {"colors",      colors()},
        {"hasHostBackdrop", true}
    }));
    if (!m_root)
        qFatal("%s", qPrintable(component.errorString()));
    m_root->setParent(this);
    connect(m_root, &QQuickItem::windowChanged, this, &TrackListView::watchQuickPresentation);
    connect(m_root, &QQuickItem::visibleChanged, this, [this] {
        if (m_root->isVisible())
            return;
        m_model->cancelReorder();
        m_model->finishEditing();
    });
    connect(m_model, &TrackListModel::currentRowChanged, this, &TrackListView::currentRowChanged);
    connect(m_model, &TrackListModel::scrollOffsetChanged, this,
            &TrackListView::scrollOffsetChanged);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TrackListView::updateStyle);
    connect(&engine, &EditorQmlEngine::languageChanged, this, &TrackListView::retranslate);
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, &TrackListView::updateStyle);
    updateStyle();
}

TrackListView::~TrackListView() {
    if (m_presentationWindow)
        m_presentationWindow->removeEventFilter(this);
    disconnect(m_root, nullptr, this, nullptr);
    delete m_root;
}

QVariantMap TrackListView::colors() const {
    const SingletonRegistry::Scope scope(m_context);
    const auto *theme = ThemeManager::instance();
    QVariantMap colors;
    for (const auto *key : {"surface.window",
                            "surface.panel",
                            "surface.popup",
                            "text.primary",
                            "text.secondary",
                            "control.fill.default",
                            "control.fill.hover",
                            "control.fill.pressed",
                            "control.border.default",
                            "control.foreground.disabled",
                            "text.emphasis",
                            "tooltip.background",
                            "tooltip.border",
                            "tooltip.text",
                            "border.subtle",
                            "selection.inactiveFill",
                            "editor.trackHover",
                            "editor.dropIndicator",
                            "button.mute.checked.foreground",
                            "button.mute.checked.fill",
                            "button.mute.checkedHover.fill",
                            "button.mute.checkedPressed.fill",
                            "button.solo.checked.foreground",
                            "button.solo.checked.fill",
                            "button.solo.checkedHover.fill",
                            "button.solo.checkedPressed.fill",
                            "meter.trackBack",
                            "meter.clipped",
                            "meter.safe",
                            "meter.warning",
                            "meter.critical",
                            "meter.readout",
                            "meter.peakHold"})
        colors.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return colors;
}

void TrackListView::updateStyle() {
    const SingletonRegistry::Scope scope(m_context);
    m_root->setProperty("colors", colors());
    m_root->setProperty("controlFont", QGuiApplication::font());
    QVariantList tracks;
    for (int index = 0; index < 12; ++index)
        tracks.append(AppColorPalette::instance()->baseColor(index));
    m_root->setProperty("trackColors", tracks);
}

void TrackListView::retranslate() {
    const SingletonRegistry::Scope scope(m_context);
    for (int index = 0; index < m_model->trackCount(); ++index)
        m_model->trackAt(index)->refreshSingerComboPresentation();
}

bool TrackListView::routeWheel(QWheelEvent *event) {
    if (event->modifiers() == Qt::AltModifier)
        emit wheelVerScale(event);
    else if (event->modifiers() == Qt::NoModifier)
        emit wheelVerScroll(event);
    else
        return false;
    event->accept();
    return true;
}

bool TrackListView::openContextMenu(bool keyboard, const QPointF &position) {
    auto *root = rootObject();
    const auto index = keyboard ? currentRow() : rowAt(position);
    auto *track = trackAt(index);
    if (!root || !track)
        return false;
    const auto point = keyboard ? rowRect(index).center() : position;
    QMetaObject::invokeMethod(root, "openTrackMenu", Q_ARG(QVariant, QVariant::fromValue(track)),
                              Q_ARG(QVariant, QVariant::fromValue(point)));
    return true;
}

void TrackListView::restoreSingerFocus(QQuickItem *opener) {
    const auto source = m_presentationWindow;
    const QPointer<QQuickItem> returnTo(opener);
    QMetaObject::invokeMethod(this, [this, source, returnTo] {
        if (!source || source != m_presentationWindow || !source->isVisible() ||
            !m_root->isVisible() || QGuiApplication::modalWindow())
            return;
        const auto *active = QGuiApplication::focusWindow();
        if (active && active != source && active->isVisible())
            return;
        auto *target = returnTo && returnTo->window() == source && returnTo->isVisible() &&
                                     returnTo->isEnabled()
                           ? returnTo.data()
                           : m_root;
        target->forceActiveFocus(Qt::PopupFocusReason);
        if (QGuiApplication::applicationState() == Qt::ApplicationActive)
            source->requestActivate();
    }, Qt::QueuedConnection);
}

void TrackListView::watchQuickPresentation(QQuickWindow *window) {
    if (m_presentationWindow)
        m_presentationWindow->removeEventFilter(this);
    m_model->cancelReorder();
    m_presentationWindow = window;
    if (m_presentationWindow)
        m_presentationWindow->installEventFilter(this);
}

bool TrackListView::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_presentationWindow || !rootObject() || !rootObject()->isVisible())
        return QObject::eventFilter(watched, event);

    auto *root = rootObject();
    switch (event->type()) {
        case QEvent::Wheel: {
            auto *wheel = static_cast<QWheelEvent *>(event);
            const auto local = root->mapFromScene(wheel->position());
            if (!root->contains(local))
                break;
            QWheelEvent routed(local, wheel->globalPosition(), wheel->pixelDelta(),
                               wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                               wheel->phase(), wheel->inverted(), wheel->source(),
                               wheel->pointingDevice());
            routed.setTimestamp(wheel->timestamp());
            if (routeWheel(&routed)) {
                event->accept();
                return true;
            }
            break;
        }
        case QEvent::ContextMenu: {
            const auto *menu = static_cast<QContextMenuEvent *>(event);
            const bool keyboard = menu->reason() == QContextMenuEvent::Keyboard;
            const auto point = root->mapFromScene(menu->pos());
            auto *focused = m_presentationWindow->activeFocusItem();
            const bool targetsList = keyboard ? (focused == root || root->isAncestorOf(focused))
                                              : root->contains(point);
            if (targetsList && openContextMenu(keyboard, point)) {
                event->accept();
                return true;
            }
            break;
        }
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape && m_model->dragRow() >= 0) {
                m_model->cancelReorder();
                event->accept();
                return true;
            }
            break;
        case QEvent::TouchCancel:
        case QEvent::WindowDeactivate:
            m_model->cancelReorder();
            break;
        default:
            break;
    }
    return QObject::eventFilter(watched, event);
}

TrackListModel *TrackListView::trackModel() const {
    return m_model;
}

QSize TrackListView::sizeHint() const {
    // The dock uses this before the Quick scene receives its first geometry.
    return {256, 192};
}

int TrackListView::trackCount() const {
    return m_model->trackCount();
}

TrackControlView *TrackListView::trackAt(int index) const {
    return m_model->trackAt(index);
}

int TrackListView::currentRow() const {
    return m_model->currentRow();
}

void TrackListView::setCurrentRow(int row) {
    m_model->setCurrentRow(row);
}

QRectF TrackListView::rowRect(int index) const {
    return m_model->rowRect(index);
}

int TrackListView::rowAt(const QPointF &position) const {
    return m_model->rowAt(position);
}

qreal TrackListView::scrollOffset() const {
    return m_model->scrollOffset();
}

qreal TrackListView::maximumScrollOffset() const {
    return m_model->maximumScrollOffset();
}

void TrackListView::setScrollOffset(qreal value) {
    m_model->setScrollOffset(value);
}

void TrackListView::setRowHeight(qreal value) {
    m_model->setRowHeight(value);
}

bool TrackListView::moveTrackRow(int from, int to) {
    return m_model->move(from, to);
}
