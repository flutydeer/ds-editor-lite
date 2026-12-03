#include "DialogFooterItem.h"

#include "UI/Utils/ScreenTextImage.h"
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include <QDialog>
#include <QPainter>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>
#include <QStyleOptionButton>
#include <utility>

DialogFooterItem::DialogFooterItem(PlatformDialogButtonBox &box, QQuickItem &root)
    : QQuickItem(&root), m_box(box) {
    setFlag(ItemHasContents);
    setZ(-1);
    const auto resize = [this, &root] {
        setSize(root.size());
        invalidate();
    };
    connect(&root, &QQuickItem::widthChanged, this, resize);
    connect(&root, &QQuickItem::heightChanged, this, resize);
    connect(&root, SIGNAL(appearanceChanged()), this, SLOT(invalidate()));
    connect(&root, SIGNAL(pressedCommand(QObject*)), this, SLOT(pressCommand(QObject*)));
    connect(&root, SIGNAL(activateDefault()), this, SLOT(activateDefault()));
    connect(&root, SIGNAL(cancelRequested()), this, SLOT(cancel()));
    box.installEventFilter(this);
    resize();
}

void DialogFooterItem::setBackdrop(std::function<QImage()> backdrop) {
    m_backdrop = std::move(backdrop);
    invalidate();
}

void DialogFooterItem::setWindowOrigin(QPointF origin) {
    m_windowOrigin = origin;
    invalidate();
}

void DialogFooterItem::addButton(Button &command) {
    if (m_controls.contains(&command))
        return;
    QVariant result;
    QMetaObject::invokeMethod(parentItem(), "addCommand", Q_RETURN_ARG(QVariant, result),
                              Q_ARG(QVariant, QVariant::fromValue<QObject *>(&command)));
    auto *item = qobject_cast<QQuickItem *>(result.value<QObject *>());
    if (!item)
        qFatal("The dialog button could not be created");
    Control control;
    control.item = item;
    control.noSystemBackground = command.testAttribute(Qt::WA_NoSystemBackground);
    command.setAttribute(Qt::WA_NoSystemBackground);
    m_controls.insert(&command, control);
    synchronizeControl(command, *item);
    command.installEventFilter(this);
    connect(&command, &Button::pressed, this, &DialogFooterItem::invalidate, Qt::UniqueConnection);
    connect(&command, &Button::released, this, &DialogFooterItem::invalidate, Qt::UniqueConnection);
    connect(&command, &Button::toggled, this, &DialogFooterItem::invalidate, Qt::UniqueConnection);
    connect(&command, &QObject::destroyed, this, [this, key = &command] {
        if (auto entry = m_controls.take(key); entry.item) {
            entry.item->deleteLater();
            invalidate();
        }
    });
    invalidate();
}

void DialogFooterItem::removeButton(Button &command) {
    auto entry = m_controls.take(&command);
    if (entry.item) {
        command.removeEventFilter(this);
        disconnect(&command, nullptr, this, nullptr);
        command.setAttribute(Qt::WA_NoSystemBackground, entry.noSystemBackground);
        entry.item->setVisible(false);
        entry.item->deleteLater();
        invalidate();
    }
}

QQuickItem *DialogFooterItem::control(const Button &command) const {
    return m_controls.value(&command).item;
}

void DialogFooterItem::pressCommand(QObject *object) {
    auto *command = qobject_cast<Button *>(object);
    if (command && (command->focusPolicy() & Qt::ClickFocus))
        command->setFocus(Qt::MouseFocusReason);
}

void DialogFooterItem::activateDefault() {
    Button *mainDefault = nullptr;
    for (auto *entry : m_box.buttons()) {
        auto *command = qobject_cast<Button *>(entry);
        auto *item = command ? control(*command) : nullptr;
        if (!item || !item->isVisible())
            continue;
        if (item->hasActiveFocus() && command->autoDefault()) {
            command->click();
            return;
        }
        if (command->isDefault())
            mainDefault = command;
    }
    if (mainDefault)
        mainDefault->click();
}

void DialogFooterItem::cancel() {
    if (auto *dialog = qobject_cast<QDialog *>(m_box.window()))
        dialog->reject();
}

void DialogFooterItem::invalidate() {
    polish();
    update();
}

bool DialogFooterItem::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Paint) {
        if (auto *button = qobject_cast<Button *>(watched); button && m_controls.contains(button)) {
            const auto &known = m_controls[button];
            if (known.text != button->text() || known.iconKey != button->icon().cacheKey() ||
                known.isDefault != button->isDefault())
                invalidate();
            return true;
        }
    }
    if (auto *command = qobject_cast<Button *>(watched)) {
        if (auto *item = control(*command))
            synchronizeControl(*command, *item);
    }
    switch (event->type()) {
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::LayoutRequest:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::EnabledChange:
        case QEvent::StyleChange:
        case QEvent::FontChange:
        case QEvent::PaletteChange:
        case QEvent::DynamicPropertyChange:
            invalidate();
            break;
        default:
            break;
    }
    return false;
}

void DialogFooterItem::synchronizeControl(const Button &button, QQuickItem &item) {
    item.setVisible(button.isVisibleTo(&m_box));
    const auto boxOffset = m_box.parentWidget() ? m_box.pos() : QPoint();
    item.setPosition(boxOffset + button.mapTo(&m_box, QPoint()));
    item.setSize(button.size());
    item.setEnabled(button.isEnabled());
    item.setProperty("commandText", button.text());
    item.setProperty("hint", button.toolTip());
}

void DialogFooterItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged)
        invalidate();
}

void DialogFooterItem::updatePolish() {
    if (!window() || size().isEmpty())
        return;
    const auto dpr = window()->effectiveDevicePixelRatio();
    auto backdrop = m_backdrop ? m_backdrop() : QImage();
    if (backdrop.isNull()) {
        backdrop = QImage((size() * dpr).toSize(), QImage::Format_RGB32);
        backdrop.setDevicePixelRatio(dpr);
        backdrop.fill(m_box.palette().window().color());
    }
    ScreenTextImage frame(backdrop);
    QPainter painter(&frame);
    const auto origin = (m_windowOrigin + mapToScene(QPointF())) * dpr;
    painter.translate((origin - QPointF(origin.toPoint())) / dpr);
    for (auto it = m_controls.begin(); it != m_controls.end(); ++it) {
        const auto *button = it.key();
        auto *item = it->item.data();
        if (!item)
            continue;
        synchronizeControl(*button, *item);
        if (!item->isVisible())
            continue;
        const QPoint pos = item->position().toPoint();
        it->text = button->text();
        it->iconKey = button->icon().cacheKey();
        it->isDefault = button->isDefault();
        auto opt = button->styleOption();
        const bool hovered = item->property("hovered").toBool();
        opt.state.setFlag(QStyle::State_MouseOver, hovered);
        if (!parentItem()->property("widgetHandlesKeys").toBool())
            opt.state.setFlag(QStyle::State_HasFocus, item->hasActiveFocus());
        if (item->property("down").toBool()) {
            opt.state.setFlag(QStyle::State_Sunken);
            opt.state.setFlag(QStyle::State_Raised, false);
        }
        painter.save();
        painter.translate(pos);
        painter.setClipRect(button->rect());
        painter.setFont(button->font());
        // Style evaluation runs on the GUI thread. The scene graph only consumes
        // the image so platform themes and stylesheet icons stay thread-safe.
        if (button->testAttribute(Qt::WA_StyledBackground)) {
            QStyleOption background;
            background.initFrom(button);
            background.state.setFlag(QStyle::State_MouseOver, hovered);
            button->style()->drawPrimitive(QStyle::PE_Widget, &background, &painter, button);
        }
        button->style()->drawControl(QStyle::CE_PushButton, &opt, &painter, button);
        painter.restore();
    }
    painter.end();
    m_frame = frame;
    update();
}

QSGNode *DialogFooterItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) {
    if (!window() || m_frame.isNull()) {
        delete oldNode;
        return nullptr;
    }
    struct FrameNode final : QSGNode {
        QSGImageNode *image = nullptr;
        qint64 key = 0;
    };
    auto *node = static_cast<FrameNode *>(oldNode);
    if (!node) {
        node = new FrameNode;
        node->image = window()->createImageNode();
        node->image->setOwnsTexture(true);
        node->image->setFiltering(QSGTexture::Nearest);
        node->appendChildNode(node->image);
    }
    if (node->key != m_frame.cacheKey()) {
        auto *texture = window()->createTextureFromImage(m_frame);
        if (!texture) {
            delete node;
            return nullptr;
        }
        node->image->setTexture(texture);
        node->key = m_frame.cacheKey();
    }
    node->image->setRect(boundingRect());
    return node;
}
