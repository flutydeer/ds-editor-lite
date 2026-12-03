#include "PianoKeyboardBase.h"

#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include <lite/GUI/Controls/TouchClaimFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QMetaMethod>
#include <QMouseEvent>
#include <QWheelEvent>

PianoKeyboardBase::PianoKeyboardBase(PianoKeyboardItem *item, QWidget *parent, bool detachable)
    : QQuickWidget(parent), m_item(item) {
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    if (detachable) {
        m_presentation = new QuickWidgetPresentation(*this, *m_item);
        addQuickWidgetBackground(*this, *m_presentation->fallbackSlot());
    } else {
        setContent({}, nullptr, m_item);
        addQuickWidgetBackground(*this, *m_item);
    }
    // Hover belongs to the visible widget. The offscreen Quick window has its own cursor origin.
    m_item->setAcceptHoverEvents(false);
    m_item->setKeyboardFont(font());
    refreshThemeColors();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &PianoKeyboardBase::refreshThemeColors);
    connect(m_item, &PianoKeyboardItem::pointerPressed, this,
            [this] { TouchClaimFilter::stopAncestorScrollers(this); });
    connect(m_item, &PianoKeyboardItem::wheelScroll, this, [this](QWheelEvent *event) {
        if (isSignalConnected(QMetaMethod::fromSignal(&PianoKeyboardBase::wheelScroll))) {
            event->accept();
            emit wheelScroll(event);
        }
    });
}

void PianoKeyboardBase::attachQuickPresentation(QQuickItem *slot) {
    if (!m_presentation)
        return;
    m_item->cancelPointer();
    m_presentation->attach(slot);
    m_item->setAcceptHoverEvents(slot != nullptr);
}

bool PianoKeyboardBase::event(QEvent *event) {
    if (!m_presentation || !m_presentation->isExternal()) {
        if (event->type() == QEvent::Leave || event->type() == QEvent::Hide)
            m_item->cancelPointer();
        else if (event->type() == QEvent::MouseMove)
            m_item->hoverAt(static_cast<QMouseEvent *>(event)->position());
    }
    const bool handled = QQuickWidget::event(event);
    if (event->type() == QEvent::FontChange)
        m_item->setKeyboardFont(font());
    return handled;
}

QColor PianoKeyboardBase::whiteKeyColor() const {
    return m_item->whiteKeyColor();
}

void PianoKeyboardBase::setWhiteKeyColor(const QColor &color) {
    m_item->setWhiteKeyColor(color);
}

QColor PianoKeyboardBase::blackKeyColor() const {
    return m_item->blackKeyColor();
}

void PianoKeyboardBase::setBlackKeyColor(const QColor &color) {
    m_item->setBlackKeyColor(color);
}

QColor PianoKeyboardBase::dividerColor() const {
    return m_item->dividerColor();
}

void PianoKeyboardBase::setDividerColor(const QColor &color) {
    m_item->setDividerColor(color);
}

void PianoKeyboardBase::setHoveredKeyIndex(int key) {
    m_item->setHoveredKeyIndex(key);
}

void PianoKeyboardBase::setTrackColorIndex(int index) {
    m_trackColorIndex = index;
    refreshThemeColors();
}

void PianoKeyboardBase::setHeldKey(int key, bool held) {
    m_item->setHeldKey(key, held);
}

void PianoKeyboardBase::clearHeldKeys() {
    m_item->clearHeldKeys();
}

bool PianoKeyboardBase::isKeyHeld(int key) const {
    return m_item->isKeyHeld(key);
}

void PianoKeyboardBase::setKeyRange(double top, double bottom) {
    m_item->setKeyRange(top, bottom);
}

void PianoKeyboardBase::refreshThemeColors() {
    m_item->setHighlightColor(AppColorPalette::instance()->keyHighlight(m_trackColorIndex));
}
