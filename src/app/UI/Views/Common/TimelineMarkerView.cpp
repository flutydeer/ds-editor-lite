#include "TimelineMarkerView.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/Support/SystemUtils.h>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>

namespace {
    const QUrl editorSource(QStringLiteral("qrc:/ui/TimelineMarkerForm.qml"));

    QVariantMap properties(TimelineMarkerEditor *editor, bool popup) {
        return {
            {"editor",       QVariant::fromValue(editor)},
            {"popup",        popup                      },
            {"nativeBorder", SystemUtils::isWindows11() }
        };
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

TimelineMarkerPopup::TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QObject *owner)
    : TransportPopupWindow(owner), m_editor(new TimelineMarkerEditor(kind, owner, this)) {
}

void TimelineMarkerPopup::showAt(const QPoint &globalPos) {
    if (m_editor->isTempo())
        m_editor->resetTapTempo();
    showFormAt(globalPos, editorSource, properties(m_editor, true));
}
