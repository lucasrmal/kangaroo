#pragma once

#include <QDate>
#include <QModelIndex>
#include <QSet>
#include <QWidget>
#include <functional>

class QAbstractItemView;
class QLabel;
class QLineEdit;
class QStyleOptionViewItem;
class QToolButton;

namespace KLib {

// Searches the display text in a table or tree without filtering its rows.
class ItemViewSearchBar : public QWidget {
  Q_OBJECT

 public:
  ItemViewSearchBar(QAbstractItemView* view, QWidget* parent);
  void open();
  void installHighlightDelegate();
  void setPlaceholderText(const QString& text);
  void enableRowNavigation(bool groupChildren = false);
  void setMatchAction(std::function<void()> action, const QString& hint);
  void setReverseRows(bool reverse) { m_reverseRows = reverse; }
  // Opt in to date modifiers. Top-level date cells supply a QDate in UserRole.
  void setDateColumn(int column, const QString& format);
  void setFlagColumn(int column, int role = Qt::DisplayRole) {
    m_flagColumn = column;
    m_flagRole = role;
  }
  void setExcludedColumns(const QSet<int>& columns) { m_excluded = columns; }
  void setCanSelect(std::function<bool()> canSelect) {
    m_canSelect = std::move(canSelect);
  }

  // Called by the view's delegate with its initialized style option.
  bool paintMatch(QPainter* painter, QStyleOptionViewItem option,
                  const QModelIndex& index) const;

 private:
  QString parseQuery();
  bool matchesFilters(int row) const;
  void collectMatches(const QModelIndex& parent);
  void refresh(bool navigate = true);
  void moveRow(int step, bool groupChildren);
  void moveMatch(int step);

  QAbstractItemView* m_view;
  QLineEdit* m_input;
  QLabel* m_count;
  QToolButton* m_previous;
  QToolButton* m_next;
  QSet<int> m_excluded;
  bool m_reverseRows = false;
  int m_dateColumn = -1;
  int m_flagColumn = -1;
  int m_flagRole = Qt::DisplayRole;
  bool m_flaggedOnly = false;
  QString m_dateFormat;
  QString m_text;
  QDate m_from;
  QDate m_to;
  std::function<void()> m_matchAction;
  std::function<bool()> m_canSelect = [] { return true; };
  QVector<QPair<QModelIndex, int>> m_matches;
  int m_current = -1;
};

}  // namespace KLib
