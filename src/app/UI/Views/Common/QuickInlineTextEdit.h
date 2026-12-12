#pragma once

#include <QColor>
#include <QDeadlineTimer>
#include <QEvent>
#include <QFont>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>

class QQuickItem;
class QTouchEvent;
class QuickInlineTextVisual;

struct InlineTextStyle {
    Q_GADGET
    Q_PROPERTY(QString accessibleName MEMBER accessibleName)
    Q_PROPERTY(qreal fieldPadding READ fieldPadding)
    Q_PROPERTY(bool fullBorder MEMBER fullBorder)
    Q_PROPERTY(int alignment READ alignment)

public:
    qreal fieldPadding() const { return horizontalPadding + 2 + int(fullBorder); }
    int alignment() const { return int(horizontalAlignment); }

    QColor foreground, background, underline;
    QColor selection, selectedText;
    qreal horizontalPadding = 4;
    qreal radius = 2;
    bool fullBorder = false;
    QString accessibleName;
    QColor outline;
    Qt::Alignment horizontalAlignment; // Empty follows the text direction.
    qreal rightRadius = -1;            // The trailing corners otherwise use radius.
};

// Single-line editing inside the owning Quick scene. Its caller decides which
// model entry is edited and how to navigate between adjacent entries.
class QuickInlineTextEdit final : public QObject {
    Q_OBJECT

public:
    using Style = InlineTextStyle;

    explicit QuickInlineTextEdit(QQuickItem *host);
    ~QuickInlineTextEdit() override;
    bool showAt(const QRectF &rect, const QString &text, const QFont &font, const Style &style,
                bool navigationEnabled = false);
    void setGeometry(const QRectF &rect);
    bool isEditing() const { return m_editing && !m_field.isNull(); }

    bool menuVisible() const;
    bool contains(const QPointF &globalPosition) const;
    bool relayTouchBegin(const QPointF &globalPosition);
    void relayTouchMove(const QPointF &globalPosition);
    void relayTouchEnd(const QPointF &globalPosition);
    void relayTouchCancel();

public slots:
    void submit();
    void cancel();
    void navigate(bool backwards);
    void menuVisibilityChanged(bool visible);
    void updateInput(const QString &text, const QString &preedit, int cursor, int start, int end);

signals:
    void editingStarted(const QString &value, const QFont &font, const InlineTextStyle &style,
                        bool navigationEnabled);
    void contextMenuRequested(QPointF position);
    void textChanged(const QString &value);
    void textSubmitted(const QString &value);
    void editCancelled();
    void navigationRequested(const QString &value, bool backwards);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool ensureField();
    bool finish(bool commitInputMethod);
    bool handleFieldTouch(QTouchEvent *event);
    void sendTouchMouse(QEvent::Type type, const QPointF &globalPosition, Qt::MouseButton button,
                        Qt::MouseButtons buttons);
    QQuickItem *const m_host;
    QPointer<QQuickItem> m_field;
    QuickInlineTextVisual *m_visual = nullptr;
    bool m_menuVisible = false;
    quint64 m_session = 0;
    bool m_editing = false;
    bool m_menuOwnsFocus = false;
    QDeadlineTimer m_longPressDeadline{QDeadlineTimer::Forever};
    QPointF m_touchStart, m_touchPosition;
    int m_fieldTouchId = -1;
    bool m_touching = false;
};
