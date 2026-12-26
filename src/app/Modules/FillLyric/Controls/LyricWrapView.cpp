#include "LyricWrapView.h"
#include "Modules/FillLyric/Utils/QssParser.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Dialogs/Base/DialogPrompt.h"
#include "UI/Quick/PixelAlignment.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Views/Common/EditorTouchpadPointerSource.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QAction>
#include <QEvent>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QPainter>
#include <QWheelEvent>

namespace FillLyric {
    namespace {
        class LyricCanvas final : public PixelAlignedPaintedItem {
        public:
            LyricCanvas(LyricWrapView &view, QQuickItem *parent)
                : PixelAlignedPaintedItem(parent), m_view(view) {
                setAcceptedMouseButtons(Qt::NoButton);
                setZ(1);
            }

            void paint(QPainter *painter) override {
                m_view.paintViewport(*painter);
            }

            void wheelEvent(QWheelEvent *event) override {
                m_view.wheel(event);
            }

        private:
            LyricWrapView &m_view;
        };
    }

    LyricWrapView::LyricWrapView(const QString &qss, LyricLanguageContextPtr languageContext,
                                 G2pService *g2pService, QQuickItem *parent)
        : QQuickItem(parent), m_font(QGuiApplication::font()),
          m_pan([this](QPointF movement, QPointF displacement) {
              applyScrollOffset(scrollOffset() + movement.y(), displacement.y());
          }),
          m_languageContext(std::move(languageContext)), m_g2pService(g2pService) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        setFlag(ItemIsFocusScope);
        auto &engine = sharedEditorQmlEngine();
        installEditorQuickIcons(engine);
        setStyleSheetContent(qss);
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                [this] { setStyleSheetContent(ThemeManager::instance()->lyricStyleSheet()); });
        m_form = createEditorSceneItem(engine, *this, QUrl(QStringLiteral("qrc:/ui/LyricPreview.qml")),
            {{"editor", QVariant::fromValue(this)}});
        connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, [this] {
            auto font = QGuiApplication::font();
            font.setPointSizeF(m_font.pointSizeF());
            setFont(font);
        });
        if (!m_canvas)
            qFatal("The lyric preview has no grid");
    }

    void LyricWrapView::attachGrid(QQuickItem *viewport, qreal rowWidth) {
        m_viewport = viewport;
        m_rowWidth = rowWidth;
        m_canvas = new LyricCanvas(*this, viewport);
        EditorTouchpadPointerSource::addSurface(m_canvas);
        const auto resizeCanvas = [this] { m_canvas->setSize(m_viewport->size()); };
        connect(viewport, &QQuickItem::widthChanged, this, resizeCanvas);
        connect(viewport, &QQuickItem::heightChanged, this, resizeCanvas);
        connect(m_viewport, &QQuickItem::heightChanged, this, &LyricWrapView::layoutRows);
        resizeCanvas();
        layoutRows();
        m_scrollInput.setScrollTarget(
            Qt::Vertical,
            {[this] { return scrollOffset(); }, [this](double pos) { setScrollOffset(pos); },
             [this](double pos) {
                 return qBound(0.0, pos, qMax(0.0, m_contentHeight - m_viewport->height()));
             },
             [this] { return m_viewport->height() * .15; },
             [this] { return m_contentHeight > m_viewport->height(); },
             [this](double delta, Qt::ScrollPhase phase) {
                 const auto maximum = m_contentHeight - m_viewport->height();
                 m_pan.pan({0, scrollOffset()}, {0, delta}, {0, maximum}, m_viewport->size(),
                           phase);
             }});
    }

    LyricWrapView::~LyricWrapView() {
        if (m_canvas && m_canvas->parentItem())
            disconnect(m_canvas->parentItem(), nullptr, this, nullptr);
        if (m_viewport)
            disconnect(m_viewport, nullptr, this, nullptr);
        m_canvas = nullptr;
        m_viewport = nullptr;
        delete m_form;
    }

    void LyricWrapView::setStyleSheetContent(const QString &qss) {
        // The theme's lyric stylesheet supplies function-valued color lists for the grid.
        static const QRegularExpression comments(QStringLiteral(R"(/\*.*?\*/)"),
                                                  QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression declaration(QStringLiteral(
            R"(\bqproperty-([\w]+)\s*:\s*([\w]+)\s*\(([^()]*)\))"));
        QString text = qss;
        text.remove(comments);
        QHash<QString, QString> values;
        auto matches = declaration.globalMatch(text);
        while (matches.hasNext()) {
            const auto match = matches.next();
            values.insert(match.captured(1), match.captured(3));
        }

        m_style = {};
        m_style.surface = ThemeManager::instance()->semanticColor(ThemeToken::SurfaceInput);
        const auto brushes = [&](const QString &key, QVector<QBrush> &target) {
            const auto next = QssParser::parseBrushes(values.value(key), target.size());
            if (next.size() == target.size())
                target = next;
        };
        const auto pens = [&](const QString &key, QVector<QPen> &target) {
            const auto next = QssParser::parsePens(values.value(key), target.size());
            if (next.size() == target.size())
                target = next;
        };
        brushes("cellBackgroundBrush", m_style.cellBackgroundBrush);
        brushes("handleBackgroundBrush", m_style.handleBrush);
        pens("cellLyricPen", m_style.cellLyricPen);
        pens("cellSyllablePen", m_style.cellSyllablePen);
        pens("cellBorderPen", m_style.cellBorderPen);
        const auto selected = QssParser::parseBrushes(values.value("cellListSelectedFillBrush"), 1);
        if (!selected.isEmpty())
            m_style.selectedLine = selected.first();
        const auto splitter = QssParser::parsePens(values.value("splitterPen"), 1);
        if (!splitter.isEmpty())
            m_style.splitter = splitter.first();
        if (m_canvas)
            m_canvas->update();
    }

    void LyricWrapView::init(const QList<QList<LangNote>> &noteLists) {
        cancelEdit();
        m_scrollInput.stop();
        qDeleteAll(m_rows);
        m_rows.clear();
        const auto syllables = syllableFont();
        for (auto notes : noteLists) {
            if (notes.isEmpty())
                continue;
            if (m_languageContext && m_g2pService) {
                const auto results = m_g2pService->convert(notes, *m_languageContext);
                for (qsizetype i = 0; i < results.size(); ++i) {
                    auto &note = notes[i];
                    const auto &result = results.at(i);
                    if (note.language == QStringLiteral("unknown"))
                        note.language = result.language;
                    if (note.g2pId == kUnknownG2pId || note.g2pId.isEmpty())
                        note.g2pId = result.g2pId;
                    note.syllable = result.pronunciation;
                    note.candidates = result.candidates;
                }
            }
            auto *row = new CellList(notes, this);
            row->measure(font(), syllables);
            m_rows.append(row);
        }
        layoutRows();
    }

    QFont LyricWrapView::syllableFont() const {
        auto face = font();
        if (face.pointSize() >= 3)
            face.setPointSize(face.pointSize() - 3);
        return face;
    }

    void LyricWrapView::setFont(const QFont &font) {
        if (m_font == font)
            return;
        m_font = font;
        const auto syllables = syllableFont();
        for (auto *row : m_rows)
            row->measure(font, syllables);
        layoutRows();
        emit fontSizeChanged();
    }

    void LyricWrapView::measureRow(CellList *row) {
        row->measure(font(), syllableFont());
        layoutRows();
    }

    void LyricWrapView::layoutRows() {
        if (!m_canvas)
            return;
        qreal top = 0;
        qsizetype count = 0;
        // Wrap across the frame minus the scroll bar. The viewport clips the two border pixels.
        for (auto *row : m_rows) {
            row->layout(top, m_rowWidth);
            top = row->bounds().bottom();
            count += row->m_cells.size();
        }
        if (m_contentHeight != top) {
            m_contentHeight = top;
            emit metricsChanged();
        }
        if (count != m_noteCount) {
            m_noteCount = count;
            emit noteCountChanged(m_noteCount);
        }
        setScrollOffset(scrollOffset());
        m_canvas->update();
    }

    void LyricWrapView::setRowWidth(qreal width) {
        if (m_rowWidth == width)
            return;
        m_rowWidth = width;
        layoutRows();
    }

    void LyricWrapView::setFoldLeftText(const QString &text) {
        if (m_foldText == text)
            return;
        m_foldText = text;
        emit foldTextChanged();
    }

    void LyricWrapView::setCountText(const QString &text) {
        if (m_countText == text)
            return;
        m_countText = text;
        emit countTextChanged();
    }

    void LyricWrapView::paintViewport(QPainter &painter) const {
        if (!m_canvas)
            return;
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(0, -m_scrollOffset);
        const QRectF visible = m_viewport->boundingRect().translated(0, m_scrollOffset);
        const auto syllables = syllableFont();
        const auto first = std::lower_bound(
            m_rows.cbegin(), m_rows.cend(), visible.top(),
            [](const CellList *row, qreal top) { return row->bounds().bottom() < top; });
        for (auto row = first; row != m_rows.cend() && (*row)->y() <= visible.bottom(); ++row)
            (*row)->draw(painter, visible, m_style, font(), syllables, m_hoverCell,
                         *row == m_hoverRow);
    }

    CellList *LyricWrapView::rowAt(QPointF pos) const {
        const auto it = std::lower_bound(
            m_rows.cbegin(), m_rows.cend(), pos.y(),
            [](const CellList *row, qreal y) { return row->bounds().bottom() < y; });
        return it != m_rows.cend() && (*it)->bounds().contains(pos) ? *it : nullptr;
    }

    QRectF LyricWrapView::viewportRect() const {
        return m_viewport ? m_viewport->mapRectToItem(this, m_viewport->boundingRect()) : QRectF{};
    }

    QPointF LyricWrapView::mapContentToView(QPointF point) const {
        return m_viewport ? m_viewport->mapToItem(this, point - QPointF(0, m_scrollOffset)) : QPointF{};
    }

    void LyricWrapView::setScrollOffset(qreal value) {
        m_pan.reset();
        const auto next =
            m_viewport ? qBound(0.0, value, qMax(0.0, m_contentHeight - m_viewport->height())) : 0;
        applyScrollOffset(next, 0);
    }

    void LyricWrapView::applyScrollOffset(qreal position, qreal displacement) {
        if (position + displacement == m_scrollOffset && displacement == m_displacement)
            return;
        m_scrollOffset = position + displacement;
        m_displacement = displacement;
        emit scrollOffsetChanged();
        if (m_canvas)
            m_canvas->update();
    }

    void LyricWrapView::ensureVisible(const LyricCell *cell) {
        if (!m_viewport)
            return;
        m_scrollInput.stop();
        setScrollOffset(scrollOffset());
        const auto rect = cell->bounds();
        if (rect.top() < m_scrollOffset)
            setScrollOffset(rect.top());
        else if (rect.bottom() > m_scrollOffset + m_viewport->height())
            setScrollOffset(rect.bottom() - m_viewport->height());
    }

    void LyricWrapView::wheel(QWheelEvent *event) {
        if (event->modifiers() & Qt::ControlModifier) {
            const auto delta = event->angleDelta().y() / 120.0;
            auto face = font();
            if (qAbs(delta) >= .25 && face.pointSizeF() + delta >= 9) {
                face.setPointSizeF(face.pointSizeF() + delta);
                setFont(face);
            }
            event->accept();
        } else if (!m_scrollInput.handleWheel(event,
                                              WheelInputController::Action::VerticalScroll)) {
            event->ignore();
        }
    }

    QList<LyricCell *> LyricWrapView::selectedCells() const {
        QList<LyricCell *> selected;
        for (const auto *row : m_rows)
            for (auto *cell : row->m_cells)
                if (cell->selected)
                    selected.append(cell);
        return selected;
    }

    QList<CellList *> LyricWrapView::selectedRows() const {
        QList<CellList *> selected;
        for (auto *row : m_rows)
            if (row->handleSelected || row->rowSelected)
                selected.append(row);
        return selected;
    }

    void LyricWrapView::clearSelection(bool keepCells) {
        for (auto *row : m_rows) {
            row->rowSelected = row->handleSelected = false;
            if (!keepCells)
                for (auto *cell : row->m_cells)
                    cell->selected = false;
        }
    }

    void LyricWrapView::press(QPointF pos, int button, int modifiers) {
        m_scrollInput.stop();
        m_cursor = pos + QPointF(0, m_scrollOffset);
        if (button == Qt::LeftButton)
            m_press = m_cursor;
        auto *row = rowAt(m_cursor);
        auto *cell = row ? row->cellAt(m_cursor) : nullptr;
        const bool handle = row && row->handleRect().contains(m_cursor);
        if (button == Qt::RightButton &&
            ((cell && cell->selected) || (handle && row->handleSelected)))
            return;
        if (handle) {
            if (!(modifiers & Qt::ControlModifier))
                clearSelection();
            row->handleSelected = true;
            for (auto *entry : row->m_cells)
                entry->selected = true;
        } else if (cell) {
            clearSelection(modifiers & (Qt::ControlModifier | Qt::ShiftModifier));
            cell->selected = true;
        } else {
            clearSelection();
        }
        m_canvas->update();
    }

    void LyricWrapView::selectRange(QPointF start, QPointF end) {
        auto *row = rowAt(end);
        const auto *cell = row ? row->cellAt(end) : nullptr;
        const bool sameBand =
            cell && start.y() >= cell->bounds().top() && start.y() <= cell->bounds().bottom();
        if (sameBand ? end.x() < start.x() : end.y() < start.y())
            qSwap(start, end);
        for (auto *line : m_rows) {
            line->rowSelected = line->handleSelected = false;
            line->selectCells(start, end);
        }
        m_canvas->update();
    }

    void LyricWrapView::movePointer(QPointF pos, int buttons, int modifiers) {
        m_cursor = pos + QPointF(0, m_scrollOffset);
        if ((buttons & Qt::LeftButton) && !(modifiers & Qt::ShiftModifier) &&
            (m_cursor - m_press).manhattanLength() > 10) {
            selectRange(m_press, m_cursor);
            return;
        }
        auto *row = rowAt(m_cursor);
        auto *cell = row ? row->cellAt(m_cursor) : nullptr;
        auto *handle = row && row->handleRect().contains(m_cursor) ? row : nullptr;
        if (m_hoverCell == cell && m_hoverRow == handle)
            return;
        m_hoverCell = cell;
        m_hoverRow = handle;
        m_canvas->update();
    }

    void LyricWrapView::clearHover() {
        if (!m_hoverCell && !m_hoverRow)
            return;
        m_hoverRow = nullptr;
        m_hoverCell = nullptr;
        m_canvas->update();
    }

    void LyricWrapView::release(QPointF pos, int button, int modifiers) {
        if (button != Qt::LeftButton)
            return;
        m_cursor = pos + QPointF(0, m_scrollOffset);
        if (modifiers & Qt::ShiftModifier)
            selectRange(m_anchor, m_cursor);
        else {
            m_anchor = m_cursor;
            if ((m_cursor - m_press).manhattanLength() > 10)
                selectRange(m_press, m_cursor);
        }
    }

    void LyricWrapView::moveRows(const QList<CellList *> &rows, bool up) {
        if (rows.isEmpty() || (up ? rows.first() == m_rows.first() : rows.last() == m_rows.last()))
            return;
        for (qsizetype i = 0; i < rows.size(); ++i) {
            const auto idx = m_rows.indexOf(rows.at(up ? i : rows.size() - i - 1));
            m_rows.swapItemsAt(idx, idx + (up ? -1 : 1));
        }
        layoutRows();
    }

    void LyricWrapView::removeRows(const QList<CellList *> &rows) {
        for (auto *row : rows) {
            m_rows.removeOne(row);
            delete row;
        }
        layoutRows();
    }

    void LyricWrapView::removeCells(const QList<LyricCell *> &cells) {
        if (cells.isEmpty())
            return;
        QSet<CellList *> affected;
        for (auto *cell : cells) {
            auto *row = cell->row();
            row->m_cells.removeOne(cell);
            affected.insert(row);
            delete cell;
        }
        QList<CellList *> empty;
        for (auto *row : affected)
            if (row->m_cells.isEmpty())
                empty.append(row);
        removeRows(empty);
    }

    void LyricWrapView::addRow(qsizetype index) {
        auto *row = new CellList({LangNote{}}, this);
        m_rows.insert(index, row);
        measureRow(row);
    }

    void LyricWrapView::splitRow(LyricCell *cell) {
        auto *row = cell->row();
        const auto index = row->m_cells.indexOf(cell);
        if (index <= 0)
            return;
        auto *next = new CellList({}, this);
        next->m_cells = row->m_cells.mid(index);
        row->m_cells.resize(index);
        for (auto *entry : next->m_cells)
            entry->setParent(next);
        m_rows.insert(m_rows.indexOf(row) + 1, next);
        layoutRows();
    }

    bool LyricWrapView::keyPressed(int key, int modifiers) {
        if (key == Qt::Key_Delete) {
            removeCells(selectedCells());
            return true;
        }
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            moveRows(selectedRows(), key == Qt::Key_Up);
            return true;
        }
        if (key == Qt::Key_A && (modifiers & Qt::ControlModifier)) {
            for (auto *row : m_rows)
                for (auto *cell : row->m_cells)
                    cell->selected = true;
            m_canvas->update();
            return true;
        }
        if (key == Qt::Key_F2 || key == Qt::Key_Return) {
            const auto cells = selectedCells();
            if (cells.size() != 1)
                return false;
            ensureVisible(cells.first());
            editAt(cells.first()->lyricRect().center() - QPointF(0, m_scrollOffset));
            return true;
        }
        return false;
    }

    QPointF LyricWrapView::menuPosition() const {
        const auto cells = selectedCells();
        return (cells.isEmpty() ? m_cursor : cells.first()->lyricRect().center()) -
               QPointF(0, m_scrollOffset);
    }

    void LyricWrapView::editAt(QPointF pos) {
        const auto point = pos + QPointF(0, m_scrollOffset);
        const auto *row = rowAt(point);
        auto *cell = row ? row->cellAt(point) : nullptr;
        if (!cell || !cell->lyricRect().contains(point))
            return;
        m_editCell = cell;
        emit editRequested(cell->lyricRect().translated(0, -m_scrollOffset), cell->lyric());
    }

    void LyricWrapView::commitEdit(const QString &text) {
        if (!m_editCell)
            return;
        m_editCell->row()->editLyric(m_editCell, text);
        cancelEdit();
    }

    void LyricWrapView::cancelEdit() {
        m_editCell = nullptr;
    }

    QList<QuickMenuEntry> LyricWrapView::menuAt(QPointF pos) {
        if (m_actions)
            m_actions->deleteLater();
        m_actions = new QObject(this);
        const auto point = pos + QPointF(0, m_scrollOffset);
        auto *row = rowAt(point);
        if (!row)
            return {};
        auto *cell = row->cellAt(point);
        const bool handle = row->handleRect().contains(point);
        const auto cells = selectedCells();
        const auto rows = selectedRows();
        QList<QuickMenuEntry> items;
        const auto action = [&](const QString &title, QObject *owner, auto callback,
                                bool enabled = true) {
            auto *command = new QAction(title, m_actions);
            command->setEnabled(enabled);
            connect(command, &QAction::triggered, owner, callback);
            items.append(QuickMenuEntry{command});
        };
        const auto separator = [&] { items.append(QuickMenuEntry{}); };
        if (cell && cell->selected && cells.size() > 1 && cell->lyricRect().contains(point)) {
            action(tr("clear cells"), this, [this] {
                for (auto *entry : selectedCells())
                    entry->row()->clearCell(entry);
                layoutRows();
            });
            const bool sameRow = cells.size() == row->m_cells.size() &&
                                 std::all_of(cells.cbegin(), cells.cend(),
                                             [row](auto *entry) { return entry->row() == row; });
            action(sameRow ? tr("delete line") : tr("delete cells"), this,
                   [this] { removeCells(selectedCells()); });
        } else if (handle && rows.size() > 1) {
            action(tr("delete lines"), this, [this] { removeRows(selectedRows()); });
            action(
                tr("move up"), this, [this] { moveRows(selectedRows(), true); },
                rows.first() != m_rows.first());
            action(
                tr("move down"), this, [this] { moveRows(selectedRows(), false); },
                rows.last() != m_rows.last());
        } else if (cell) {
            if (cell->note()->candidates.size() > 1)
                for (const auto &candidate : cell->note()->candidates)
                    action(candidate, cell,
                           [cell, candidate] { cell->row()->changeSyllable(cell, candidate); });
            action(
                QCoreApplication::translate("LyricCell", "Custom Syllables"), cell, [this, cell] {
                    if (!window())
                        return;
                    auto *prompt = DialogPrompt::open(
                        *window(), DialogPrompt::Kind::TextInput,
                        QCoreApplication::translate("LyricCell", "Please input syllables"), {},
                        [cell = QPointer(cell),
                         viewport = QPointer(m_viewport)](const auto &answer) {
                            if (cell && answer && !answer->isEmpty())
                                cell->row()->changeSyllable(cell, *answer);
                            if (viewport)
                                viewport->forceActiveFocus(Qt::PopupFocusReason);
                        },
                        QStringLiteral("lyricSyllable"));
                    prompt->setTitle(QCoreApplication::translate("LyricCell", "Custom Syllables"));
                });
            if (cell->lyricRect().contains(point)) {
                separator();
                action(QCoreApplication::translate("LyricCell", "clear cell"), cell, [this, cell] {
                    cell->row()->clearCell(cell);
                    layoutRows();
                });
                action(row->m_cells.size() == 1
                           ? QCoreApplication::translate("LyricCell", "delete line")
                           : QCoreApplication::translate("LyricCell", "delete cell"),
                       cell, [this, cell] { removeCells({cell}); });
                action(QCoreApplication::translate("LyricCell", "add prev cell"), cell,
                       [cell, row] { row->insertEmpty(row->m_cells.indexOf(cell)); });
                action(QCoreApplication::translate("LyricCell", "add next cell"), cell,
                       [cell, row] { row->insertEmpty(row->m_cells.indexOf(cell) + 1); });
                if (row->m_cells.first() != cell)
                    action(QCoreApplication::translate("LyricCell", "linebreak"), cell,
                           [this, cell] { splitRow(cell); });
            }
        } else if (handle || (cells.isEmpty() && rows.isEmpty())) {
            row->rowSelected = true;
            m_canvas->update();
            action(CellList::tr("append cell"), row,
                   [row] { row->insertEmpty(row->m_cells.size()); });
            separator();
            action(CellList::tr("delete line"), row, [this, row] { removeRows({row}); });
            action(CellList::tr("add prev line"), row,
                   [this, row] { addRow(m_rows.indexOf(row)); });
            action(CellList::tr("add next line"), row,
                   [this, row] { addRow(m_rows.indexOf(row) + 1); });
            separator();
            if (row != m_rows.first())
                action(CellList::tr("move up"), row, [this, row] { moveRows({row}, true); });
            if (row != m_rows.last())
                action(CellList::tr("move down"), row, [this, row] { moveRows({row}, false); });
        }
        return items;
    }
}
