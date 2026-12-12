#include "DialogSummary.h"

#include <QFontMetrics>
#include <QGuiApplication>
#include <QTextDocument>

bool DialogLabel::isRich() const {
    return Qt::mightBeRichText(text);
}

QSize DialogLabel::size(int width) const {
    if (text.isEmpty())
        return {0, 0};
    if (isRich()) {
        QTextDocument document;
        document.setDocumentMargin(0);
        document.setDefaultFont(font);
        document.setHtml(text);
        if (width < 0)
            document.adjustSize();
        else
            document.setTextWidth(width);
        return {qCeil(document.idealWidth()), qCeil(document.size().height())};
    }
    const QFontMetrics metrics(font);
    const auto wrapped = [&](int lineWidth) {
        return metrics.boundingRect(QRect(0, 0, lineWidth, 2000), Qt::TextWordWrap, text).size();
    };
    if (width >= 0)
        return wrapped(width);
    // Balance short paragraphs at the same font-relative measures as Qt's word-wrapped labels.
    const int measure = qMax(1, metrics.averageCharWidth()) * 80;
    auto size = wrapped(measure);
    if (size.height() < 4 * metrics.lineSpacing() && size.width() > measure / 2)
        size = wrapped(measure / 2);
    if (size.height() < 2 * metrics.lineSpacing() && size.width() > measure / 4)
        size = wrapped(measure / 4);
    return size;
}

DialogLabel DialogSummary::headingLabel() const {
    auto font = QGuiApplication::font();
    font.setPointSize(13);
    return {heading, font};
}

DialogLabel DialogSummary::descriptionLabel() const {
    return {description, QGuiApplication::font()};
}

int DialogSummary::preferredWidth() const {
    return qMax(headingLabel().size().width(), descriptionLabel().size().width());
}

int DialogSummary::heightForWidth(int width, bool keepPreferredHeight) const {
    if (isEmpty())
        return 0;
    const auto height = [width, keepPreferredHeight](const DialogLabel &label) {
        const int wrapped = label.size(width).height();
        // Before the first layout pass a window minimum may exceed the preferred line length.
        return keepPreferredHeight ? qMax(label.size().height(), wrapped) : wrapped;
    };
    const int gap = heading.isEmpty() || description.isEmpty() ? 0 : 8;
    return 12 + height(headingLabel()) + gap + height(descriptionLabel());
}
