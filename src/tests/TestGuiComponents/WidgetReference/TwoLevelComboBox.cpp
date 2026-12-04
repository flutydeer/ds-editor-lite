#include "TwoLevelComboBox.h"

#include <lite/GUI/Utils/IconUtils.h>
#include <QPainter>
#include <QStyleOptionToolButton>

namespace {
    void populateMenu(Menu &target, const QuickMenu &source) {
        for (auto *action : source.actions()) {
            if (auto *subMenu = QuickMenu::fromAction(action)) {
                auto *branch = new Menu(subMenu->title(), &target);
                branch->setProperty("quickMenu", QVariant::fromValue(subMenu));
                branch->menuAction()->setProperty("singerIdentifier",
                                                 action->property("singerIdentifier"));
                populateMenu(*branch, *subMenu);
                target.addMenu(branch);
            } else {
                target.addAction(action);
            }
        }
    }
}

TwoLevelComboBox::TwoLevelComboBox(QWidget *parent)
    : QToolButton(parent), m_actions(new SingerMenuActions(this)), m_menu(new Menu(this)) {
    setMenu(m_menu);
    setPopupMode(InstantPopup);
    setMinimumHeight(24);
    connect(m_actions, &SingerMenuActions::currentDataChanged, this, &TwoLevelComboBox::currentDataChanged);
    connect(m_actions, &SingerMenuActions::currentTextChanged, this, &TwoLevelComboBox::currentTextChanged);
    connect(m_actions, &SingerMenuActions::itemsPopulated, this, &TwoLevelComboBox::itemsPopulated);
    connect(m_actions, &SingerMenuActions::presentationChanged, this, [this] {
        update();
        updateGeometry();
    });
}

TwoLevelComboBox::~TwoLevelComboBox() = default;

void TwoLevelComboBox::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event)
    QPainter painter(this);
    QStyleOptionToolButton opt;
    opt.initFrom(this);
    // 只让 Qt style 绘制按钮背景；文本和箭头由控件自绘，确保 QSS color 能统一生效。
    opt.features = QStyleOptionToolButton::None;
    opt.toolButtonStyle = Qt::ToolButtonTextOnly;
    style()->drawComplexControl(QStyle::CC_ToolButton, &opt, &painter, this);

    const QColor textColor = opt.palette.color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                               QPalette::ButtonText);
    QRect textRect = opt.rect;
    textRect.adjust(8, 0, -28, 0);
    painter.setPen(textColor);
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                     currentText().isEmpty() ? tr("Please select") : currentText());

    constexpr int menuButtonWidth = 28;
    // 箭头沿用项目的 SVG 染色工具，并用 QRectF 计算位置，避免高 DPI 缩放下整数坐标
    // 造成轻微偏移。ComboBox 如需自绘箭头，应复用同样的 IconUtils + QRectF 方式。
    const QRectF controlRect(QPointF(opt.rect.topLeft()), QSizeF(opt.rect.size()));
    const QSizeF arrowSize(16, 16);
    const QRectF arrowRect(controlRect.left() + controlRect.width() - menuButtonWidth +
                               (menuButtonWidth - arrowSize.width()) / 2.0,
                           controlRect.top() + (controlRect.height() - arrowSize.height()) / 2.0,
                           arrowSize.width(), arrowSize.height());
    const auto arrowIcon = IconUtils::createTintedSvgIcon(":svg/icons/chevron_down_16_regular.svg",
                                                          arrowSize.toSize(), textColor, textColor);
    const auto arrowPixmap =
        arrowIcon.pixmap(arrowSize.toSize(), isEnabled() ? QIcon::Normal : QIcon::Disabled);
    painter.drawPixmap(arrowRect.topLeft(), arrowPixmap);
}

void TwoLevelComboBox::wheelEvent(QWheelEvent *event) {
    if (processWheelEventPolicy(this, event))
        return;
    QToolButton::wheelEvent(event);
}

QSize TwoLevelComboBox::sizeHint() const {
    QStyleOptionToolButton opt;
    opt.initFrom(this);
    opt.features = QStyleOptionToolButton::MenuButtonPopup;
    opt.toolButtonStyle = Qt::ToolButtonTextOnly;
    const QFontMetrics fm = fontMetrics();
    QString text = currentText().isEmpty() ? tr("Please select") : currentText();
    QSize textSize = fm.size(Qt::TextSingleLine, text);
    textSize.setWidth(textSize.width() + 36);

    // Use default height, will be overridden by stylesheet or explicit size setting
    textSize.setHeight(QToolButton::sizeHint().height());

    return style()->sizeFromContents(QStyle::CT_ToolButton, &opt, textSize, this);
}

QSize TwoLevelComboBox::minimumSizeHint() const {
    return sizeHint();
}

QString TwoLevelComboBox::currentText() const {
    return m_actions->currentText();
}

SingerInfo TwoLevelComboBox::currentSinger() const {
    return m_actions->currentSinger();
}

SpeakerInfo TwoLevelComboBox::currentSpeaker() const {
    return m_actions->currentSpeaker();
}

bool TwoLevelComboBox::isInheritSelected() const {
    return m_actions->isInheritSelected();
}

Menu *TwoLevelComboBox::mainMenu() const {
    return m_menu;
}

Menu *TwoLevelComboBox::groupMenuForSinger(const SingerInfo &singer) const {
    const auto *group = m_actions->groupMenuForSinger(singer);
    if (!group)
        return nullptr;
    for (auto *branch : m_menu->findChildren<Menu *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (branch->property("quickMenu").value<QuickMenu *>() == group)
            return branch;
    }
    return nullptr;
}

void TwoLevelComboBox::rebuildMenu() const {
    m_menu->clear();
    qDeleteAll(m_menu->findChildren<Menu *>(QString(), Qt::FindDirectChildrenOnly));
    populateMenu(*m_menu, *m_actions->mainMenu());
}

void TwoLevelComboBox::setCurrentData(const SingerInfo &singer, const SpeakerInfo &speaker, bool preferInherit) {
    m_actions->setCurrentData(singer, speaker, preferInherit);
}

void TwoLevelComboBox::setDisplayTextOverride(const QString &text) {
    m_actions->setDisplayTextOverride(text);
}

void TwoLevelComboBox::clearDisplayTextOverride() {
    m_actions->clearDisplayTextOverride();
}

void TwoLevelComboBox::setCheckedInjectedAction(QAction *action) {
    m_actions->setCheckedInjectedAction(action);
}

void TwoLevelComboBox::setShowInheritItem(bool show) {
    m_actions->setShowInheritItem(show);
}

void TwoLevelComboBox::addItem(const QString &text, const SingerInfo &singer, const SpeakerInfo &speaker) {
    m_actions->addItem(text, singer, speaker);
    rebuildMenu();
}

void TwoLevelComboBox::addGroup(const QString &name) const {
    m_actions->addGroup(name);
    rebuildMenu();
}

void TwoLevelComboBox::addItemToGroup(const QString &group, const QString &text, const SingerInfo &singer, const SpeakerInfo &speaker) {
    m_actions->addItemToGroup(group, text, singer, speaker);
    rebuildMenu();
}

void TwoLevelComboBox::clearInjectedActions() const {
    m_actions->clearInjectedActions();
    rebuildMenu();
}

QAction *TwoLevelComboBox::addInjectedActionToSinger(const SingerInfo &singer, const QString &text) const {
    auto *action = m_actions->addInjectedActionToSinger(singer, text);
    rebuildMenu();
    return action;
}

QAction *TwoLevelComboBox::addInjectedSeparatorToSinger(const SingerInfo &singer) const {
    auto *action = m_actions->addInjectedSeparatorToSinger(singer);
    rebuildMenu();
    return action;
}

void TwoLevelComboBox::clear() {
    m_actions->clear();
    rebuildMenu();
}

void TwoLevelComboBox::setLoadingText(const QString &text) {
    m_actions->setLoadingText(text);
}

void TwoLevelComboBox::setItems(const QList<PackageInfo> &packages) {
    m_actions->setItems(packages);
    rebuildMenu();
}
