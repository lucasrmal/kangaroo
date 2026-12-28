#include "itemviewsearchbar.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QRegularExpression>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>

#include "../core.h"

namespace KLib {

namespace {
int topLevelRow(QModelIndex index) {
  while (index.parent().isValid()) index = index.parent();
  return index.row();
}

class SearchHighlightDelegate : public QStyledItemDelegate {
 public:
  explicit SearchHighlightDelegate(ItemViewSearchBar* bar)
      : QStyledItemDelegate(bar), m_bar(bar) {}

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    if (m_bar->isVisible()) {
      QStyleOptionViewItem opt(option);
      initStyleOption(&opt, index);
      if (m_bar->paintMatch(painter, opt, index)) return;
    }
    QStyledItemDelegate::paint(painter, option, index);
  }

 private:
  ItemViewSearchBar* m_bar;
};
}  // namespace

void ItemViewSearchBar::installHighlightDelegate() {
  m_view->setItemDelegate(new SearchHighlightDelegate(this));
}

ItemViewSearchBar::ItemViewSearchBar(QAbstractItemView* view, QWidget* parent)
    : QWidget(parent), m_view(view), m_input(new QLineEdit(this)) {
  hide();
  auto* bar = new QHBoxLayout(this);
  bar->setContentsMargins(0, 0, 0, 0);
  auto* closeButton = new QToolButton(this);
  closeButton->setAutoRaise(true);
  auto* closeAction =
      new QAction(Core::icon("close"), tr("Close search"), this);
  closeAction->setShortcut(Qt::Key_Escape);
  closeAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  addAction(closeAction);
  closeButton->setDefaultAction(closeAction);
  connect(closeAction, &QAction::triggered, this, [this] {
    m_input->clear();
    hide();
    m_view->setFocus();
  });
  m_input->setPlaceholderText(tr("Search all columns"));
  m_input->setClearButtonEnabled(true);
  setFocusProxy(m_input);
  bar->addWidget(closeButton);
  bar->addWidget(m_input);
  m_count = new QLabel;
  m_previous = new QToolButton;
  m_next = new QToolButton;
  m_previous->setFocusPolicy(Qt::TabFocus);
  m_next->setFocusPolicy(Qt::TabFocus);
  m_previous->setText(tr("Previous"));
  m_next->setText(tr("Next"));
  bar->addWidget(m_count);
  bar->addWidget(m_previous);
  bar->addWidget(m_next);

  connect(m_input, &QLineEdit::textChanged, this, [this] { refresh(); });
  connect(m_input, &QLineEdit::returnPressed, this, [this] {
    if (!m_matchAction) {
      moveMatch(1);
    } else if (m_current >= 0 && m_canSelect() &&
               m_view->selectionModel()->isSelected(m_matches[m_current].first)) {
      m_matchAction();
    }
  });
  connect(m_previous, &QToolButton::clicked, this, [this] { moveMatch(-1); });
  connect(m_next, &QToolButton::clicked, this, [this] { moveMatch(1); });

  // Wait for the model to finish a batch of changes before scanning it.
  auto* timer = new QTimer(this);
  timer->setSingleShot(true);
  connect(timer, &QTimer::timeout, this, [this] {
    // A background update must not undo an explicit selection in the view.
    refresh(isAncestorOf(QApplication::focusWidget()));
  });
  auto changed = [this, timer] {
    if (m_input->text().isEmpty()) return;
    m_matches.clear();
    m_current = -1;
    timer->start(0);
  };
  auto* model = view->model();
  connect(model, &QAbstractItemModel::layoutChanged, this, changed);
  connect(model, &QAbstractItemModel::modelReset, this, changed);
  connect(model, &QAbstractItemModel::dataChanged, this, changed);
  connect(model, &QAbstractItemModel::rowsInserted, this, changed);
  connect(model, &QAbstractItemModel::rowsRemoved, this, changed);
  connect(model, &QAbstractItemModel::rowsMoved, this, changed);
  refresh();
}

void ItemViewSearchBar::open() {
  show();
  m_input->setFocus();
  m_input->selectAll();
  if (m_current < 0) moveMatch(1);
}

void ItemViewSearchBar::setPlaceholderText(const QString& text) {
  m_input->setPlaceholderText(text);
}

void ItemViewSearchBar::setMatchAction(std::function<void()> action,
                                       const QString& hint) {
  m_matchAction = std::move(action);
  const auto tip = m_input->toolTip();
  m_input->setToolTip(tip.isEmpty() ? hint : tip + "\n" + hint);
}

void ItemViewSearchBar::setDateColumn(int column, const QString& format) {
  m_dateColumn = column;
  m_dateFormat = format;
  m_input->setPlaceholderText(tr("Search transactions — hover for filters"));
  m_input->setToolTip(
      tr("Search text skips dates. Put filters before or after the text.\n"
         "is:flagged matches flagged transactions. Combine it with text or dates.\n"
         "from:2026-01-01 and to:2026-01-31 include both endpoints.\n"
         "on:2026-01-15 matches that day. on:2026 matches the whole year.\n"
         "near:2026-01-15 includes January 12 through 18 (±3 days).\n"
         "Add within:7 for ±7 days, or within:0 for the exact date.\n"
         "Use YYYY, YYYY-MM-DD, MM-DD-YYYY or your ledger format (%1).\n"
         "Numeric dates accept - or /. A year spans January through December.\n"
         "Up and Down move between matching transactions.")
          .arg(format));

  enableRowNavigation(true);
}

void ItemViewSearchBar::enableRowNavigation(bool groupChildren) {
  for (auto key : {Qt::Key_Up, Qt::Key_Down}) {
    auto* shortcut = new QShortcut(key, m_input);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, [this, key, groupChildren] {
      const int direction = key == Qt::Key_Up ? -1 : 1;
      moveRow(m_reverseRows ? -direction : direction, groupChildren);
    });
  }
}

QString ItemViewSearchBar::parseQuery() {
  m_text = m_input->text();
  if (m_dateColumn < 0) return {};

  m_flaggedOnly = false;
  m_from = {};
  m_to = {};
  m_text = m_text.trimmed();
  QDate nearStart, nearEnd;
  int within = -1;
  auto intersect = [this](QDate start, QDate end) {
    if (start.isValid() && (!m_from.isValid() || start > m_from)) m_from = start;
    if (end.isValid() && (!m_to.isValid() || end < m_to)) m_to = end;
  };

  // Peel one modifier at a time from either end, preserving the text between.
  static const QString modifier =
      R"((?:(from|to|on|near|within):\s*([A-Za-z]{3}\s+\d{1,2}\s+\d{4}|\S*)|(is:\s*flagged)))";
  static const QRegularExpression prefix(
      "^" + modifier + R"((?=\s|$))",
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression suffix(
      R"((?:^|\s))" + modifier + "$",
      QRegularExpression::CaseInsensitiveOption);
  while (!m_text.isEmpty()) {
    auto match = prefix.match(m_text);
    if (!match.hasMatch()) match = suffix.match(m_text);
    if (!match.hasMatch()) break;

    const QString key = match.captured(1).toLower();
    const QString value = match.captured(2);
    m_text.remove(match.capturedStart(), match.capturedLength());
    m_text = m_text.trimmed();

    if (!match.captured(3).isEmpty()) {
      m_flaggedOnly = true;
      continue;
    }
    if (key == "within") {
      if (within >= 0) return tr("Use within: only once");
      static const QRegularExpression days(R"(^\d+$)");
      bool ok;
      within = value.toInt(&ok);
      if (!ok || !days.match(value).hasMatch())
        return tr("Enter a non-negative number of days");
      continue;
    }

    static const QRegularExpression yearOnly(R"(^\d{4}$)");
    const bool isYear = yearOnly.match(value).hasMatch();
    const QString numeric = QString(value).replace('-', '/');
    QDate date = isYear ? QDate(value.toInt(), 1, 1)
                        : QDate::fromString(numeric, "yyyy/M/d");
    if (!date.isValid()) date = QDate::fromString(numeric, "M/d/yyyy");
    if (!date.isValid()) {
      date = QDate::fromString(numeric, QString(m_dateFormat).replace('-', '/'));
      // Qt 5 interprets two-digit years relative to 1900.
      if (date.isValid() && !m_dateFormat.contains("yyyy")) {
        date = date.addYears(100);
      }
    }
    if (!date.isValid()) return tr("Invalid date — use YYYY or YYYY-MM-DD");

    const QDate end = isYear ? QDate(date.year(), 12, 31) : date;
    if (key == "near") {
      if (nearStart.isValid()) return tr("Use near: only once");
      nearStart = date;
      nearEnd = end;
    } else {
      intersect(key == "to" ? QDate() : date, key == "from" ? QDate() : end);
    }
  }

  // Resolve the window after parsing so within: can appear on either side.
  if (nearStart.isValid()) {
    const int days = within < 0 ? 3 : within;
    intersect(nearStart.addDays(-days), nearEnd.addDays(days));
  } else if (within >= 0) {
    return tr("Use within: with near:");
  }
  if (m_from.isValid() && m_to.isValid() && m_from > m_to)
    return tr("Empty date range");
  return {};
}

bool ItemViewSearchBar::matchesFilters(int row) const {
  if (m_flaggedOnly && !m_view->model()
                            ->index(row, m_flagColumn, m_view->rootIndex())
                            .data(m_flagRole)
                            .toBool())
    return false;
  if (!m_from.isValid() && !m_to.isValid()) return true;
  const QDate date = m_view->model()
                         ->index(row, m_dateColumn, m_view->rootIndex())
                         .data(Qt::UserRole)
                         .toDate();
  return date.isValid() && (!m_from.isValid() || date >= m_from) &&
         (!m_to.isValid() || date <= m_to);
}

bool ItemViewSearchBar::paintMatch(QPainter* painter, QStyleOptionViewItem opt,
                                   const QModelIndex& index) const {
  if (m_matches.isEmpty() || m_excluded.contains(index.column())) return false;
  if (!m_text.isEmpty() && index.column() == m_dateColumn) return false;
  const QString value = opt.text;
  if (m_text.isEmpty() &&
      (index.column() != m_dateColumn || index.parent().isValid()))
    return false;
  const QString query = m_text.isEmpty() ? value : m_text;
  if (query.isEmpty()) return false;
  int pos = value.indexOf(query, 0, Qt::CaseInsensitive);
  if (pos < 0) return false;
  if (!matchesFilters(topLevelRow(index))) return false;

  // Let the style paint the selection, icon and focus frame. Draw the text
  // separately so every occurrence can have its own background.
  QStyle* style = m_view->style();
  QRect rect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, m_view);
  const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin) + 1;
  rect.adjust(margin, 0, -margin, 0);
  opt.text.clear();
  style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, m_view);

  QVector<QTextLayout::FormatRange> highlights;
  while (pos >= 0) {
    const bool active =
        m_current >= 0 && m_matches[m_current] == qMakePair(index, pos);
    QTextCharFormat format;
    format.setForeground(Qt::black);
    format.setBackground(active ? QColor("#ffab40") : QColor("#ffed87"));
    highlights.append({pos, query.size(), format});
    pos = value.indexOf(query, pos + query.size(), Qt::CaseInsensitive);
  }

  if (rect.isEmpty()) return true;
  QTextLayout text(value, opt.font);
  QTextOption textOption;
  textOption.setWrapMode(QTextOption::NoWrap);
  text.setTextOption(textOption);
  text.beginLayout();
  QTextLine line = text.createLine();
  line.setLineWidth(rect.width());
  text.endLayout();
  painter->save();
  painter->setClipRect(rect, Qt::IntersectClip);
  painter->setPen(opt.palette.color(opt.state & QStyle::State_Selected
                                        ? QPalette::HighlightedText
                                        : QPalette::Text));
  qreal x = rect.left();
  const qreal spareWidth =
      qMax<qreal>(0, rect.width() - line.naturalTextWidth());
  if (opt.displayAlignment & Qt::AlignRight) x += spareWidth;
  if (opt.displayAlignment & Qt::AlignHCenter) x += spareWidth / 2;
  if (m_current >= 0 && m_matches[m_current].first == index) {
    // Keep the active occurrence visible even in a narrow column.
    const int end = m_matches[m_current].second + query.size();
    x -= qMax<qreal>(0, line.cursorToX(end) - rect.width());
  }
  text.draw(painter,
            QPointF(x, rect.top() + (rect.height() - line.height()) / 2),
            highlights);
  painter->restore();
  return true;
}

void ItemViewSearchBar::collectMatches(const QModelIndex& parent) {
  auto* model = m_view->model();
  const int columns = model->columnCount(parent);
  const int rows = model->rowCount(parent);
  const bool topLevel = parent == m_view->rootIndex();
  for (int i = 0; i < rows; ++i) {
    // Reverse transactions only. Keep their columns and split rows in order.
    const int row = topLevel && m_reverseRows ? rows - i - 1 : i;
    if (topLevel && !matchesFilters(row)) continue;
    if (m_text.isEmpty()) {
      m_matches.append(qMakePair(model->index(row, m_dateColumn, parent), 0));
      continue;
    }
    for (int column = 0; column < columns; ++column) {
      if (column == m_dateColumn || m_excluded.contains(column)) continue;
      const QModelIndex index = model->index(row, column, parent);
      const QString value = index.data().toString();
      int pos = 0;
      while ((pos = value.indexOf(m_text, pos, Qt::CaseInsensitive)) >= 0) {
        m_matches.append(qMakePair(index, pos));
        pos += m_text.size();
      }
    }
    const QModelIndex child = model->index(row, 0, parent);
    if (model->hasChildren(child)) collectMatches(child);
  }
}

void ItemViewSearchBar::refresh(bool navigate) {
  m_matches.clear();
  m_current = -1;
  const QString error = parseQuery();
  const bool hasQuery =
      !m_text.isEmpty() || m_flaggedOnly || m_from.isValid() || m_to.isValid();
  if (error.isEmpty() && hasQuery) collectMatches(m_view->rootIndex());
  m_previous->setEnabled(m_matches.size() > 1);
  m_next->setEnabled(m_matches.size() > 1);
  if (m_matches.isEmpty()) {
    m_count->setText(error.isEmpty() && hasQuery ? tr("No matches") : error);
    if (navigate && error.isEmpty() && hasQuery && m_canSelect())
      m_view->selectionModel()->clear();
    m_view->viewport()->update();
  } else if (!navigate) {
    m_count->setText(tr("%1 found").arg(m_matches.size()));
    m_view->viewport()->update();
  } else {
    moveMatch(1);
  }
}

void ItemViewSearchBar::moveRow(int step, bool groupChildren) {
  if (m_current < 0) {
    moveMatch(step);
    return;
  }

  // Split rows belong to their transaction, but each account in a tree
  // is an independent result, even when its parent also matches.
  auto row = [this, groupChildren](int i) {
    auto index = m_matches[i].first;
    if (groupChildren)
      while (index.parent().isValid()) index = index.parent();
    return index.sibling(index.row(), 0);
  };
  const auto currentRow = row(m_current);
  const int count = m_matches.size();
  int target = m_current;
  do {
    target = (target + step + count) % count;
    if (target == m_current) return;
  } while (row(target) == currentRow);

  // Land on the first occurrence even when navigating backwards.
  const auto targetRow = row(target);
  while (target > 0 && row(target - 1) == targetRow) --target;
  moveMatch(target - m_current);
}

void ItemViewSearchBar::moveMatch(int step) {
  if (m_matches.isEmpty()) return;
  if (m_current < 0 && step < 0) m_current = 0;
  m_current = (m_current + step + m_matches.size()) % m_matches.size();
  const QModelIndex index = m_matches[m_current].first;
  // QTreeView::scrollTo expands the ancestors of a collapsed match.
  if (m_canSelect())
    m_view->selectionModel()->setCurrentIndex(
        index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  m_view->scrollTo(index);
  m_view->viewport()->update();
  m_count->setText(tr("%1 of %2").arg(m_current + 1).arg(m_matches.size()));
}

}  // namespace KLib
