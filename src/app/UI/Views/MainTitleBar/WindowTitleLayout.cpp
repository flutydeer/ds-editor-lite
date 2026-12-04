#include "WindowTitleLayout.h"
#include "TitleBarItem.h"
#include "TitleBarSections.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QQmlListReference>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <utility>

namespace {
    constexpr std::array<const char *, WindowTitleLayout::SectionCount> names{
        "trafficSlot", "menuSlot", "selectorSlot", "captionSlot", "actionsSlot",
        "playbackSlot", "minimizeSlot", "maximizeSlot", "closeSlot"};
}

WindowTitleLayout::WindowTitleLayout(QObject &owner, const TitleBarSections &plan)
    : QObject(&owner),
      m_root(createTitleBarItem(QUrl(QStringLiteral("qrc:/ui/WindowTitleLayout.qml")), *this,
                               {{"leadingMargin", plan.leftMargin},
                                {"reserveTrafficLights", plan.trafficLightArea},
                                {"iconInset", plan.appIconInset ? 32 : 0},
                                {"menuShown", plan.mainMenu}})) {
    for (size_t i = 0; i < names.size(); ++i)
        m_slots[i] = m_root->property(names[i]).value<QQuickItem *>();
    if (plan.windowCaption) {
        QQuickItem *caption = nullptr;
        QMetaObject::invokeMethod(m_root, "createCaption", Q_RETURN_ARG(QQuickItem *, caption),
                                  Q_ARG(int, TitleBarSections::titleTextInset));
        if (!caption)
            qFatal("The title bar could not create its window caption");
    }
    const auto refreshColors = [this] {
        const auto *theme = ThemeManager::instance();
        m_root->setProperty("dividerColor", theme->semanticColor(QStringLiteral("border.subtle")));
        if (auto *caption = quickControl(Caption))
            caption->setProperty("ink", theme->semanticColor(QStringLiteral("text.primary")));
    };
    refreshColors();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, refreshColors);
}

QQuickItem *WindowTitleLayout::createMenuStrip() {
    installEditorQuickIcons(sharedEditorQmlEngine());
    QQuickItem *strip = nullptr;
    QMetaObject::invokeMethod(m_root, "createMenuStrip", Q_RETURN_ARG(QQuickItem *, strip));
    if (!strip)
        qFatal("The title bar could not create its menu strip");
    return strip;
}

void WindowTitleLayout::mountControl(Section section, QQuickItem &control) {
    QMetaObject::invokeMethod(m_root, "mountControl", Q_ARG(QQuickItem *, &control),
                              Q_ARG(QQuickItem *, m_slots[section]));
}

void WindowTitleLayout::setMenuShown(bool shown) {
    m_root->setProperty("menuShown", shown);
}

void WindowTitleLayout::setCaptionTitle(const QString &title) {
    if (auto *caption = quickControl(Caption))
        caption->setProperty("title", title);
}

void WindowTitleLayout::setCaptionFont(const QFont &font) {
    if (auto *caption = quickControl(Caption))
        caption->setProperty("titleFont", font);
}

void WindowTitleLayout::attachQuickPresentation(QQuickItem *parent) {
    if (m_quickParent == parent)
        return;
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_quickParent = parent;
    m_root->setParentItem(parent);
    if (parent) {
        m_connections.append(connect(parent, &QQuickItem::widthChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        m_connections.append(connect(parent, &QQuickItem::heightChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        m_connections.append(connect(parent, &QQuickItem::windowChanged, this,
                                     &WindowTitleLayout::resizeQuickPresentation));
        resizeQuickPresentation();
    }
}

QQuickItem *WindowTitleLayout::quickControl(Section section) const {
    return m_slots[section]->property("control").value<QQuickItem *>();
}

void WindowTitleLayout::resizeQuickPresentation() {
    if (!m_quickParent)
        return;
    QPoint offset;
    if (auto *scene = m_root->window())
        QQuickRenderControl::renderWindowFor(scene, &offset);
    m_root->setProperty("renderOffset", QPointF(offset));
    m_root->setSize(m_quickParent->size());
}

QSize WindowTitleLayout::preferredSize() const {
    return {qCeil(m_root->property("preferredForWidth").toReal()), qCeil(m_root->implicitHeight())};
}

QSize WindowTitleLayout::minimumLayoutSize() const {
    return {qCeil(m_root->property("minimumWidth").toReal()), qCeil(m_root->implicitHeight())};
}

QList<QRect> WindowTitleLayout::dividerRects() const {
    QList<QRect> result;
    const QQmlListReference dividers(m_root, "dividers");
    for (qsizetype i = 0; i < dividers.count(); ++i) {
        const auto *item = qobject_cast<QQuickItem *>(dividers.at(i));
        if (item && item->isVisible())
            result.append(QRect(qRound(item->x()), qRound(item->y()), qRound(item->width()),
                                qRound(item->height())));
    }
    return result;
}
