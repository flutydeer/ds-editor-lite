#include "TrackListView.h"

#include "TrackSidebarGrip.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/LevelMeterItem.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickItem>
#include <QWheelEvent>

namespace {
    void registerTrackItems() {
        qmlRegisterType<TrackSidebarGrip>("DsEditor.Tracks", 1, 0, "TrackSidebarGrip");
        qmlRegisterType<LevelMeterItem>("DsEditor.Tracks", 1, 0, "LevelMeterItem");
        qmlRegisterUncreatableType<TrackListModel>("DsEditor.Tracks", 1, 0, "TrackListModel",
                                                   "Provided by the active project");
        qmlRegisterUncreatableType<TrackControlView>("DsEditor.Tracks", 1, 0, "TrackControl",
                                                     "Provided by the arrangement");
    }
}
Q_COREAPP_STARTUP_FUNCTION(registerTrackItems)

TrackListView::TrackListView(QWidget *parent)
    : QQuickWidget(parent), m_model(new TrackListModel(this)),
      m_context(SingletonRegistry::current()) {
    setObjectName(QStringLiteral("TrackListWidget"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setClearColor(Qt::transparent);
    setAcceptDrops(true);
    setAttribute(Qt::WA_AcceptTouchEvents);
    setFocusPolicy(Qt::StrongFocus);
    installEditorQuickIcons(*engine());
    setInitialProperties({
        {"tracks",      QVariant::fromValue(m_model)},
        {"controlFont", font()                      },
        {"colors",      colors()                    }
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/TrackSidebar.qml")));
    if (auto *root = rootObject()) {
        root->setProperty("hasHostBackdrop", true);
        addQuickWidgetBackground(*this, *root,
                                 [root](QPointF p) { root->setProperty("windowOrigin", p); });
    }
    m_model->setNativeDragEnabled(true);
    connect(m_model, &TrackListModel::currentRowChanged, this, &TrackListView::currentRowChanged);
    connect(m_model, &TrackListModel::scrollOffsetChanged, this,
            &TrackListView::scrollOffsetChanged);
    connect(m_model, &TrackListModel::nativeDragRequested, this, &TrackListView::startDrag);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TrackListView::updateStyle);
    updateStyle();
}

QVariantMap TrackListView::colors() const {
    const SingletonRegistry::Scope scope(m_context);
    const auto *theme = ThemeManager::instance();
    QVariantMap colors;
    for (const auto *key : {"surface.panel",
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
    const auto palette = colors();
    setClearColor(palette.value(QStringLiteral("surface.panel")).value<QColor>());
    if (auto *root = rootObject()) {
        root->setProperty("colors", palette);
        QVariantList tracks;
        for (int index = 0; index < 12; ++index)
            tracks.append(AppColorPalette::instance()->baseColor(index));
        root->setProperty("trackColors", tracks);
    }
}

void TrackListView::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && rootObject())
        rootObject()->setProperty("controlFont", font());
    if (event->type() == QEvent::LanguageChange && m_model) {
        engine()->retranslate();
        for (int index = 0; index < m_model->trackCount(); ++index)
            m_model->trackAt(index)->refreshSingerComboPresentation();
    }
    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && m_model)
        m_model->cancelReorder();
}

void TrackListView::hideEvent(QHideEvent *event) {
    if (m_nativeDrag)
        QDrag::cancel();
    m_model->cancelReorder();
    m_model->finishEditing();
    QQuickWidget::hideEvent(event);
}

void TrackListView::wheelEvent(QWheelEvent *event) {
    if (event->modifiers() == Qt::AltModifier)
        emit wheelVerScale(event);
    else if (event->modifiers() == Qt::NoModifier)
        emit wheelVerScroll(event);
    else {
        QQuickWidget::wheelEvent(event);
        return;
    }
    event->accept();
}

bool TrackListView::event(QEvent *event) {
    if (event->type() == QEvent::TouchCancel && m_model)
        m_model->cancelReorder();
    return QQuickWidget::event(event);
}

void TrackListView::contextMenuEvent(QContextMenuEvent *event) {
    auto *root = rootObject();
    const auto index =
        event->reason() == QContextMenuEvent::Keyboard ? currentRow() : rowAt(event->pos());
    auto *track = trackAt(index);
    if (!root || !track) {
        event->ignore();
        return;
    }
    const auto point = event->reason() == QContextMenuEvent::Keyboard ? rowRect(index).center()
                                                                      : QPointF(event->pos());
    QMetaObject::invokeMethod(root, "openTrackMenu", Q_ARG(QVariant, QVariant::fromValue(track)),
                              Q_ARG(QVariant, QVariant::fromValue(point)));
    event->accept();
}

void TrackListView::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && m_model->dragRow() >= 0) {
        if (m_nativeDrag)
            QDrag::cancel();
        m_model->cancelReorder();
        event->accept();
        return;
    }
    QQuickWidget::keyPressEvent(event);
}

void TrackListView::startDrag(int row, const QPointF &pressPosition) {
    if (m_nativeDrag || row < 0 || row >= trackCount())
        return;
    const SingletonRegistry::Scope scope(m_context);
    QPointer<QDrag> drag = new QDrag(this);
    m_nativeDrag = drag;
    auto *mime = new QMimeData;
    mime->setData(QStringLiteral("application/x-ds-editor-track-row"), QByteArray::number(row));
    drag->setMimeData(mime);
    const auto rect = rowRect(row);
    const auto frame = grabFramebuffer();
    if (!frame.isNull()) {
        const qreal dpr = frame.devicePixelRatio();
        const auto pixels = QRectF(rect.topLeft() * dpr, rect.size() * dpr).toAlignedRect();
        QPixmap image(pixels.size());
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            painter.setOpacity(0.65);
            painter.drawImage(QPointF{}, frame.copy(pixels));
        }
        drag->setPixmap(image);
        drag->setHotSpot((pressPosition - rect.topLeft()).toPoint());
    }
    const QPointer<TrackListView> guard(this);
    const WindowDialogs::DialogExecution execution(this);
    drag->exec(Qt::MoveAction);
    if (!guard)
        return;
    m_nativeDrag.clear();
    m_model->cancelReorder();
    if (drag)
        drag->deleteLater();
}

void TrackListView::dragEnterEvent(QDragEnterEvent *event) {
    if (m_nativeDrag && event->source() == this) {
        event->setDropAction(Qt::MoveAction);
        event->accept();
    } else
        event->ignore();
}

void TrackListView::dragMoveEvent(QDragMoveEvent *event) {
    if (!m_nativeDrag || event->source() != this) {
        event->ignore();
        return;
    }
    m_model->moveReorder(event->position());
    event->setDropAction(Qt::MoveAction);
    event->setAccepted(m_model->dropIndicatorY() >= 0);
}

void TrackListView::dragLeaveEvent(QDragLeaveEvent *event) {
    m_model->leaveDropArea();
    event->accept();
}

void TrackListView::dropEvent(QDropEvent *event) {
    if (!m_nativeDrag || event->source() != this || m_model->dropIndicatorY() < 0) {
        event->ignore();
        return;
    }
    m_model->endReorder(event->position());
    event->setDropAction(Qt::MoveAction);
    event->accept();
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
