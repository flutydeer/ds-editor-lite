#include "TimelineMarkerView.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/SystemUtils.h>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>
#include <algorithm>

namespace {
    const QUrl editorSource(QStringLiteral("qrc:/ui/TimelineMarkerForm.qml"));

    QVariantMap properties(TimelineMarkerEditor *editor, bool popup) {
        return {
            {"editor",       QVariant::fromValue(editor)},
            {"popup",        popup                      },
            {"nativeBorder", SystemUtils::isWindows11() }
        };
    }

    QQmlEngine *popupEngine() {
        static QPointer<QQmlEngine> engine;
        if (!engine) {
            engine = new QQmlEngine(qApp);
            installEditorQuickIcons(*engine);
        }
        return engine;
    }
}

TimelineMarkerView::TimelineMarkerView(TimelineMarkerEditor::Kind kind, QWidget *parent,
                                       std::function<qint64()> now)
    : QQuickWidget(parent), m_editor(new TimelineMarkerEditor(kind, this, this, std::move(now))) {
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setClearColor(m_editor->colors().value("surface.window").value<QColor>());
    connect(m_editor, &TimelineMarkerEditor::appearanceChanged, this,
            [this] { setClearColor(m_editor->colors().value("surface.window").value<QColor>()); });
    installEditorQuickIcons(*engine());
    setInitialProperties(properties(m_editor, false));
    setSource(editorSource);
    if (auto *root = rootObject()) {
        setFixedHeight(qCeil(root->implicitHeight()));
        observeQuickWidgetOrigin(
            *this, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
        connect(root, SIGNAL(numberAccepted()), this, SIGNAL(returnPressed()));
    }
    connect(m_editor, &TimelineMarkerEditor::languageChanged, engine(), &QQmlEngine::retranslate);
}

bool TimelineMarkerView::finishEditing() {
    bool valid = false;
    if (auto *form = rootObject())
        QMetaObject::invokeMethod(form, "finishEditing", Q_RETURN_ARG(bool, valid));
    return valid;
}

bool TimelineMarkerView::event(QEvent *event) {
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier && rootObject()) {
            bool handled = false;
            QMetaObject::invokeMethod(rootObject(), "advanceFromNumber",
                                      Q_RETURN_ARG(bool, handled));
            if (handled) {
                event->accept();
                return true;
            }
        }
    }
    return QQuickWidget::event(event);
}

QSize TimelineMarkerView::sizeHint() const {
    if (auto *root = rootObject())
        return {qCeil(root->implicitWidth()), qCeil(root->implicitHeight())};
    return QQuickWidget::sizeHint();
}

TimelineMarkerPopup::TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QWidget *owner)
    : QQuickView(popupEngine(), nullptr), m_editor(new TimelineMarkerEditor(kind, owner, this)),
      m_owner(owner) {
    QObject::setParent(owner);

    setFlags(Qt::Popup | Qt::NoDropShadowWindowHint);
    setResizeMode(QQuickView::SizeRootObjectToView);
    connect(m_editor, &TimelineMarkerEditor::languageChanged, engine(), &QQmlEngine::retranslate);
    connect(m_editor, &TimelineMarkerEditor::appearanceChanged, this,
            [this] { setColor(m_editor->colors().value("surface.popup").value<QColor>()); });
    setColor(m_editor->colors().value("surface.popup").value<QColor>());
}

void TimelineMarkerPopup::showAt(const QPoint &globalPos) {
    if (!rootObject()) {
        setInitialProperties(properties(m_editor, true));
        setSource(editorSource);
    }
    auto *root = rootObject();
    if (!root)
        return;
    if (m_editor->isTempo())
        m_editor->resetTapTempo();
    if (m_owner) {
        if (auto *host = m_owner->window()->windowHandle())
            setTransientParent(host);
    }
    const QSize popupSize(qCeil(root->implicitWidth()), qCeil(root->implicitHeight()));
    auto position = globalPos;
    if (auto *screen = QGuiApplication::screenAt(globalPos)) {
        const auto bounds = screen->availableGeometry();
        if (QRect(position, popupSize).right() > bounds.right())
            position.setX(bounds.right() - popupSize.width());
        if (QRect(position, popupSize).bottom() > bounds.bottom())
            position.setY(globalPos.y() - popupSize.height());
        position.setX(std::max(position.x(), bounds.left()));
        position.setY(std::max(position.y(), bounds.top()));
        setScreen(screen);
    }
    setGeometry(QRect(position, popupSize));
    show();
    raise();
    requestActivate();
    WindowFrameUtils::applyPopupEffects(*this);
}

bool TimelineMarkerPopup::event(QEvent *event) {
    if (event->type() == QEvent::WindowDeactivate && isVisible()) {
        QTimer::singleShot(0, this, [this] {
            for (auto *window = QGuiApplication::focusWindow(); window;
                 window = window->transientParent())
                if (window == this)
                    return;
            close();
        });
    }
    return QQuickView::event(event);
}

void TimelineMarkerPopup::mousePressEvent(QMouseEvent *event) {
    if (!QRectF(QPointF(), size()).contains(event->position())) {
        close();
        event->accept();
        return;
    }
    QQuickView::mousePressEvent(event);
}

void TimelineMarkerPopup::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && rootObject()) {
        bool dismissed = false;
        QMetaObject::invokeMethod(rootObject(), "dismissMenu", Q_RETURN_ARG(bool, dismissed));
        if (!dismissed) {
            QMetaObject::invokeMethod(rootObject(), "discardEditing");
            close();
        }
        event->accept();
        return;
    }
    QQuickView::keyPressEvent(event);
}
