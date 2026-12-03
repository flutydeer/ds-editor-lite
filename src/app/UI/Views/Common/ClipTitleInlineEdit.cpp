#include "ClipTitleInlineEdit.h"
#include "QuickInlineTextEdit.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Clip.h>

#include "Controller/TrackController.h"

#include <QFontMetricsF>
#include <QQuickItem>

#include <algorithm>
#include <cmath>

namespace {
    // The ClipTitle role pads the line edit by 4px on each side - the same
    // inset the title text is painted at - and the caret needs a little room on
    // top of the widest text it may hold.
    constexpr int kTextPadding = 12;
    // The field keeps enough height for text and the insertion caret.
    constexpr int kEditorMinimumHeight = 20;
}

ClipTitleInlineEdit::ClipTitleInlineEdit(QQuickItem *host)
    : QObject(host), m_host(host), m_editor(new QuickInlineTextEdit(host)) {
    ObjectContext::bind(this);
    ObjectContext::connect(m_editor, &QuickInlineTextEdit::textSubmitted, this,
                           &ClipTitleInlineEdit::onTextSubmitted);
    connect(m_editor, &QuickInlineTextEdit::editCancelled, this, &ClipTitleInlineEdit::endSession);
    connect(m_editor, &QuickInlineTextEdit::textChanged, this, &ClipTitleInlineEdit::applyEditorWidth);
}

void ClipTitleInlineEdit::begin(const int clipId, const QRectF &titleRect, const QString &name,
                                const QFont &font) {
    if (clipId < 0 || titleRect.isEmpty())
        return;
    if (m_clipId == clipId && isEditing())
        return;
    // The target is moving on: commit what the previous clip was showing before
    // the overlay is repointed at the new one.
    submit();

    m_clipId = clipId;
    m_font = font;
    m_anchorBand = titleRect.toAlignedRect();
    const auto *theme = ThemeManager::instance();
    const QString fill = theme->colorType() == ThemeManager::ThemeColorType::Light
                             ? QStringLiteral("surface.sunken") : QStringLiteral("surface.input");
    QuickInlineTextEdit::Style style{
        theme->semanticColor(QStringLiteral("control.foreground.default")),
        theme->semanticColor(fill),
        theme->semanticColor(QStringLiteral("border.focus")),
        theme->semanticColor(QStringLiteral("selection.textFill")),
        theme->semanticColor(QStringLiteral("selection.text"))};
    style.accessibleName = tr("Clip name");
    if (!m_editor->showAt(editorRectFor(name), name, font, style))
        endSession();
}

int ClipTitleInlineEdit::editorWidthFor(const QString &text, const QFont &font,
                                        const int bandWidth) {
    const QFontMetricsF metrics(font);
    const auto textWidth =
        static_cast<int>(std::ceil(metrics.horizontalAdvance(text))) + kTextPadding;
    // Never wider than the band the name belongs to, unless that band is too
    // narrow to type in at all - then the minimum wins and the field spills.
    const auto upperBound =
        std::max(minimumEditorWidth, std::min(maximumEditorWidth, std::max(0, bandWidth)));
    return std::clamp(std::max(textWidth, 0), minimumEditorWidth, upperBound);
}

int ClipTitleInlineEdit::editorWidthFor(const QString &text) const {
    return editorWidthFor(text, m_font, m_anchorBand.width());
}

QRect ClipTitleInlineEdit::editorRectFor(const QString &text) const {
    auto rect = m_anchorBand;
    const auto hostRect = m_host->boundingRect().toAlignedRect();
    rect.setWidth(editorWidthFor(text));
    rect.setHeight(std::clamp(rect.height(), kEditorMinimumHeight,
                              std::max(kEditorMinimumHeight, hostRect.height())));
    if (hostRect.width() > 0)
        rect.setWidth(std::min(rect.width(), hostRect.width()));
    // Growing to the right is the natural reading order, but a clip near the
    // edge keeps the field on screen by sliding it left instead.
    rect.moveLeft(std::clamp(rect.left(), 0, std::max(0, hostRect.width() - rect.width())));
    rect.moveTop(std::clamp(rect.top(), 0, std::max(0, hostRect.height() - rect.height())));
    return rect;
}

void ClipTitleInlineEdit::applyEditorWidth(const QString &text) {
    if (m_clipId < 0 || !isEditing())
        return;
    m_editor->setGeometry(editorRectFor(text));
}

void ClipTitleInlineEdit::submit() {
    if (m_editor->isEditing())
        m_editor->submit();
    else
        endSession();
}

void ClipTitleInlineEdit::cancel() {
    if (m_editor->isEditing())
        m_editor->cancel();
    else
        endSession();
}

bool ClipTitleInlineEdit::isEditing() const {
    return m_editor->isEditing();
}

int ClipTitleInlineEdit::editingClipId() const {
    return m_clipId;
}

bool ClipTitleInlineEdit::containsViewportPoint(const QPointF &viewportPosition) const {
    return m_editor->contains(m_host->mapToGlobal(viewportPosition));
}

bool ClipTitleInlineEdit::relayTouchBegin(const QPointF &viewportPosition) {
    return m_editor->relayTouchBegin(m_host->mapToGlobal(viewportPosition));
}

void ClipTitleInlineEdit::relayTouchMove(const QPointF &viewportPosition) {
    m_editor->relayTouchMove(m_host->mapToGlobal(viewportPosition));
}

void ClipTitleInlineEdit::relayTouchEnd(const QPointF &viewportPosition) {
    m_editor->relayTouchEnd(m_host->mapToGlobal(viewportPosition));
}

void ClipTitleInlineEdit::relayTouchCancel() {
    m_editor->relayTouchCancel();
}

void ClipTitleInlineEdit::endSession() {
    const auto clipId = m_clipId;
    m_clipId = -1;
    if (clipId >= 0)
        emit sessionFinished(clipId);
}

void ClipTitleInlineEdit::onTextSubmitted(const QString &text) {
    const auto clipId = m_clipId;
    endSession();
    if (clipId < 0)
        return;

    const auto *clip = appModel->findClipById(clipId);
    if (!clip)
        return;

    const auto name = text.trimmed();
    if (name == clip->name())
        return;

    // The same call the clip editor toolbar uses, so the rename stays a single
    // undoable action whichever surface started it.
    auto args = Clip::ClipCommonProperties(*clip);
    args.name = name;
    trackController->onClipPropertyChanged(args);
}
