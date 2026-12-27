/*
 * Kangaroo Lib, the library of Kangaroo PFM
 * Copyright (C) 2015 Lucas Rioux-Maldague <lucasr.mal@gmail.com>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  US
 */

#include "ledgerwidget.h"

#include <QAction>
#include <QApplication>
#include <QCompleter>
#include <QCoreApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QList>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPen>
#include <QSettings>
#include <QShortcut>
#include <QTimer>
#include <QtDebug>
#include <stdexcept>

#include "../../controller/ledger/ledgercontroller.h"
#include "../../controller/ledger/ledgercontrollermanager.h"
#include "../../model/account.h"
#include "../../model/investmenttransaction.h"
#include "../../model/ledger.h"
#include "../../model/modelexception.h"
#include "../../model/transactionmanager.h"
#include "../core.h"
#include "accountselector.h"
#include "itemviewsearchbar.h"
#include "ui/dialogs/formselectaccount.h"
#include "ui/dialogs/optionsdialog.h"

namespace KLib {

//    class ControlOverlay : public QWidget
//    {
//        public:
//            ControlOverlay(QWidget *parent);

//        protected:
//            void paintEvent(QPaintEvent *event);
//    };

//    ControlOverlay::ControlOverlay(QWidget *parent)
//        : QWidget(parent)
//    {
//        setPalette(Qt::transparent);
//        setAttribute(Qt::WA_TransparentForMouseEvents);
//    }

//    void ControlOverlay::paintEvent(QPaintEvent *event)
//    {
//        Q_UNUSED(event)

//        QPainter painter(this);
//        painter.fillRect(rect(), QColor(10,10,10, 50));
//    }

LedgerAction::LedgerAction(QAction* _action, bool _isPrimary,
                           sel_func _selChanged, trig_func _trig)
    : action(_action),
      isPrimary(_isPrimary),
      onSelectionChanged(_selChanged),
      triggered(_trig) {
  QObject::connect(_action, &QAction::triggered, triggered);
}

LedgerWidgetHorizontalHeader::LedgerWidgetHorizontalHeader(
    LedgerController* _controller, QWidget* _parent)
    : QHeaderView(Qt::Horizontal, _parent), m_controller(_controller) {}

void LedgerWidgetHorizontalHeader::paintSection(QPainter* _painter,
                                                const QRect& _rect,
                                                int _logicalIndex) const {
  // Paint the stuff+background first
  _painter->save();
  QHeaderView::paintSection(_painter, _rect, _logicalIndex);
  _painter->restore();

  // If we need to paint a picture...
  if (_logicalIndex == m_controller->col_flag()) {
    //            QRect drawingRect;
    //            drawingRect.setHeight(16);
    //            drawingRect.setWidth(16);
    //            drawingRect.moveCenter(_rect.center());

    //            _painter->drawPixmap(drawingRect,
    //            Core::pixmap("flag-red-16"));

    QPixmap toPaint = Core::pixmap("flag-red-16");

    _painter->save();
    _painter->setRenderHint(QPainter::Antialiasing, true);

    // Scale it to the right size
    //                toPaint = toPaint.scaled(iconSize(),
    //                                         Qt::KeepAspectRatio);

    // Crop it so it's not too big
    int newWidth = toPaint.width();
    int newHeight = toPaint.height();

    if (toPaint.width() > _rect.width() - 4) {
      newWidth = _rect.width() - 4;
    }

    if (toPaint.height() > _rect.height() - 4) {
      newHeight = _rect.height() - 4;
    }

    toPaint = toPaint.copy(0, 0, newWidth, newHeight);

    _painter->drawPixmap(_rect.left() + (_rect.width() - toPaint.width()) / 2,
                         _rect.top() + (_rect.height() - toPaint.height()) / 2,
                         toPaint.width(), toPaint.height(), toPaint);
    _painter->restore();
  }
}

LedgerWidget::LedgerWidget(Account* _account, QWidget* parent)
    : QTreeView(parent),
      m_account(_account),
      m_ledger(_account->ledger()),
      m_controller(
          LedgerControllerManager::instance()->ledgerFor(m_account, this))
// m_overlay(nullptr)
{
  if (!m_controller) {
    throw std::invalid_argument("No ledger for this account!");
  }

  m_controller->setup();

  m_delegate = m_controller->buildDelegate(this);

  setModel(m_controller);
  setItemDelegate(m_delegate);

  m_searchBar = new ItemViewSearchBar(this, this);
  m_searchBar->setReverseRows(true);
  m_searchBar->setDateColumn(m_controller->col_date(), m_controller->dateFormat());
  m_searchBar->setFlagColumn(m_controller->col_flag());
  m_searchBar->setExcludedColumns({m_controller->col_status(),
                                   m_controller->col_flag(),
                                   m_controller->col_cleared()});
  // Changing rows submits the current draft. Search can still scroll to and
  // highlight a match without moving the selection during an edit.
  m_searchBar->setCanSelect([this] { return !inEdit(); });
  setHeader(new LedgerWidgetHorizontalHeader(m_controller, this));

  m_delegate->setColumnWidth(this);
  setSelectionBehavior(QAbstractItemView::SelectRows);
  setSelectionMode(QAbstractItemView::ExtendedSelection);

  setStyleSheet(
      "QTreeView {alternate-background-color: #F1F8FF;background-color: "
      "#F6FCFF; } "
      "QTreeView QLineEdit:focus { border: 1px solid #3979b5; }");

  setIndentation(0);
  expandAll();
  setExpandsOnDoubleClick(false);

  connect(m_delegate, &LedgerWidgetDelegate::editStarted, this,
          &LedgerWidget::onEditStarted);

  connect(m_controller, &LedgerController::changesDiscarded, this,
          &LedgerWidget::checkActions);
  connect(m_controller, &LedgerController::changesSaved, this,
          &LedgerWidget::checkActions);
  connect(m_controller, &LedgerController::showMessage, this,
          &LedgerWidget::showMessage);

  connect(m_account, &Account::modified, this, &LedgerWidget::checkActions);

  auto* resume = new QShortcut(Qt::Key_F2, this);
  resume->setEnabled(false);
  resume->setAutoRepeat(false);
  connect(resume, &QShortcut::activated, this, &LedgerWidget::resumeEditing);
  connect(m_controller, &LedgerController::editStarted, this,
          [resume] { resume->setEnabled(true); });
  connect(m_controller, &LedgerController::editFinished, this, [this, resume] {
    resume->setEnabled(false);
    m_lastEditedCell = QModelIndex();
  });
  connect(qApp, &QApplication::focusChanged, this,
          [this](QWidget* before, QWidget* after) {
            if (after == this || (!after && before && isAncestorOf(before)))
              scheduleFocusRecovery();
          });

  // Actions
  createBasicActions();
  m_searchBar->setMatchAction(
      [this] {
        auto* edit = m_basicActions[BasicLedgerAction::Edit]->action;
        if (!edit->isEnabled()) return;
        setFocus();
        edit->trigger();
      },
      tr("Enter edits the selected transaction."));

  m_controller->addExtraActions(this, [this](int weight, LedgerAction* action) {
    if (action) m_extraActions.insert(weight, action);
  });

  checkEnableActions({});
  createTransactionMenu();

  scrollToBottom();
  setMouseTracking(true);
}

LedgerWidget::~LedgerWidget() { saveColumnWidths(); }

void LedgerWidget::rowsInserted(const QModelIndex& _parent, int _start,
                                int _end) {
  QTreeView::rowsInserted(_parent, _start, _end);

  if (!_parent.isValid())  // New top level
  {
    for (int i = _start; i <= _end; ++i) {
      expand(m_controller->index(i, 0, _parent));
    }
  } else  // New sub row
  {
    expand(_parent);
  }
}

void LedgerWidget::drawRow(QPainter* _painter,
                           const QStyleOptionViewItem& _option,
                           const QModelIndex& _index) const {
  QStyleOptionViewItem newOption = _option;

  if (_index.isValid()) {
    const int row = m_controller->mapToCacheRow(_index);
    const bool flagged =
        m_controller->index(row, m_controller->col_flag()).data().toBool();
    newOption.features.setFlag(QStyleOptionViewItem::Alternate,
                               !flagged && row % 2);
    if (flagged) {
      // Leave the status column free for transaction-specific colors.
      const int status = m_controller->col_status();
      QRegion area(_option.rect);
      if (status >= 0 && !isColumnHidden(status)) {
        const QRect statusRect(columnViewportPosition(status), _option.rect.top(),
                               columnWidth(status), _option.rect.height());
        if (row % 2) _painter->fillRect(statusRect, _option.palette.alternateBase());
        area -= statusRect;
      }

      QLinearGradient stripes(0, 0, 8, 8);
      stripes.setSpread(QGradient::RepeatSpread);
      stripes.setColorAt(0, QColor(220, 45, 45, 39));
      stripes.setColorAt(0.35, QColor(220, 45, 45, 39));
      stripes.setColorAt(0.42, QColor(220, 45, 45, 10));
      stripes.setColorAt(1, QColor(220, 45, 45, 10));
      for (const QRect& rect : area) _painter->fillRect(rect, stripes);
    }
  }

  QTreeView::drawRow(_painter, newOption, _index);

  // Draw a continuous statement divider over the individual cell borders.
  if (_index.isValid() && !_index.parent().isValid() &&
      _index.row() < newTransactionRow() &&
      m_controller->transactionAtRow(_index.row())->isBannerTransaction()) {
    QRect divider = _option.rect;
    divider.setTop(divider.bottom() - 1);
    _painter->fillRect(divider, QColor(0x52, 0x67, 0x7B));
  }
}

bool LedgerWidget::askSaveDiscard() {
  if (m_controller->hasModifiedRow()) {
    int ans =
        QMessageBox::question(this, tr("Modified Transaction"),
                              tr("A transaction is currently being edited. "
                                 "Save it or discard the modifications?"),
                              QMessageBox::Save | QMessageBox::Discard |
                                  QMessageBox::Cancel,
                              QMessageBox::Cancel);

    if (ans == QMessageBox::Save) {
      commitAndCloseEditor();
      return tryToSubmit();
    }
    if (ans != QMessageBox::Discard) return false;
    discardEdit();
  }

  return true;
}

void LedgerWidget::scheduleFocusRecovery() {
  if (!inEdit()) return;
  // Let Qt finish closing the old editor and moving focus before deciding
  // whether it was lost or deliberately moved to another control.
  QTimer::singleShot(0, this, [this] {
    if (!isVisible() || !isEnabled() || !isActiveWindow() ||
        QApplication::activePopupWidget() || QApplication::activeModalWidget() ||
        (QApplication::focusWidget() && !hasFocus()))
      return;
    resumeEditing();
  });
}

void LedgerWidget::resumeEditing() {
  if (!inEdit()) return;
  if (auto* editor = m_delegate->currentEditor(); editor && editor->isVisible()) {
    editor->setFocus();
    return;
  }

  const int row = m_controller->modifiedRow();
  auto editable = [this, row](const QModelIndex& index) {
    return m_controller->mapToCacheRow(index) == row &&
           (index.flags() & Qt::ItemIsEditable) && !isColumnHidden(index.column());
  };
  QModelIndex index = currentIndex();
  if (!editable(index)) index = m_lastEditedCell;
  if (!editable(index))
    index = m_controller->firstEditableIndex(m_controller->index(row, 0));
  if (!editable(index)) return;
  const int cursor = index == m_lastEditedCell ? m_resumeCursor : -1;
  activateCell(index, true);
  if (cursor >= 0) {
    if (auto* line = qobject_cast<QLineEdit*>(m_delegate->currentEditor()))
      line->setCursorPosition(qMin(cursor, line->text().size()));
  }
}

bool LedgerWidget::eventFilter(QObject* _object, QEvent* _event) {
  if (_event && _event->type() == QEvent::KeyPress) {
    QKeyEvent* keyEvent = static_cast<QKeyEvent*>(_event);
    auto* selector = qobject_cast<AccountSelector*>(m_delegate->currentEditor());
    if (selector && _object == selector->completer()->popup()) {
      // The completion popup receives Tab before the item delegate does.
      // Let the delegate commit the account and advance exactly once.
      if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) {
        auto* popup = selector->completer()->popup();
        if (!popup->currentIndex().isValid() &&
            popup->model()->rowCount() == 1) {
          popup->setCurrentIndex(popup->model()->index(0, 0));
        }
        popup->hide();
        QCoreApplication::sendEvent(selector, keyEvent);
        return true;
      }
      return false;
    }
    switch (keyEvent->key()) {
      case Qt::Key_Return:
      case Qt::Key_Tab:
      case Qt::Key_Backtab:
        keyPressEvent(keyEvent);
        return true;
      default:
        break;
    }
  }
  return QObject::eventFilter(_object, _event);
}

void LedgerWidget::activateCell(const QModelIndex& index, bool openEditor) {
  if (!index.isValid()) return;
  setFocus();
  if (index.parent().isValid()) expand(index.parent());
  selectionModel()->setCurrentIndex(
      index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  scrollTo(index);
  if (openEditor) QTreeView::edit(index);
}

void LedgerWidget::moveField(int step) {
  const auto current = currentIndex();
  if (!current.isValid()) {
    if (inEdit())
      resumeEditing();
    else if (step > 0)
      activateCell(m_controller->firstEditableIndex(m_controller->index(0, 0)),
                   false);
    return;
  }
  const bool editing = inEdit();
  const int row = m_controller->mapToCacheRow(current);
  const auto parent = m_controller->index(row, 0);
  const int columns = m_controller->columnCount();
  int child = current.parent().isValid() ? current.row() : -1;
  int column = current.column() + step;

  // Treat the main row and its splits as one sequence of editable fields.
  do {
    const auto line = child < 0 ? parent : m_controller->index(child, 0, parent);
    for (; column >= 0 && column < columns; column += step) {
      const auto next = line.sibling(line.row(), column);
      if (!isColumnHidden(column) && (next.flags() & Qt::ItemIsEditable)) {
        activateCell(next, editing);
        return;
      }
    }
    child += step;
    column = step > 0 ? 0 : columns - 1;
  } while (editing && child >= -1 && child < m_controller->rowCount(parent));

  // Only crossing the transaction boundary submits the draft.
  if (editing && !tryToSubmit()) return;
  int nextRow = row + step;
  if (editing && step > 0) nextRow = qMin(nextRow, newTransactionRow());
  const auto next = m_controller->index(nextRow, 0);
  if (!next.isValid()) {
    selectionModel()->clear();
    return;
  }
  activateCell(step > 0 ? m_controller->firstEditableIndex(next)
                        : m_controller->lastEditableIndex(next), false);
}

void LedgerWidget::commitData(QWidget* editor) {
  // Updating the model can reset the editor's cursor before closeEditor runs.
  if (auto* line = qobject_cast<QLineEdit*>(editor))
    m_resumeCursor = line->cursorPosition();
  QTreeView::commitData(editor);
}

void LedgerWidget::closeEditor(QWidget* _editor,
                               QAbstractItemDelegate::EndEditHint _hint) {
  if (_hint == QAbstractItemDelegate::EditNextItem) {
    // We will tab ourselves!
    QTreeView::closeEditor(_editor, QAbstractItemDelegate::NoHint);
    moveField(1);
  } else if (_hint == QAbstractItemDelegate::EditPreviousItem) {
    // We will tab ourselves!
    QTreeView::closeEditor(_editor, QAbstractItemDelegate::NoHint);
    moveField(-1);
  } else if (_hint == QAbstractItemDelegate::RevertModelCache) {
    // Qt's editor delegate handles Escape before the action shortcut.
    QTreeView::closeEditor(_editor, QAbstractItemDelegate::NoHint);
    m_controller->discardChanges();
    selectionModel()->clearSelection();
  } else {
    QTreeView::closeEditor(_editor, _hint);
    scheduleFocusRecovery();
  }
}

void LedgerWidget::onEditStarted(int _row) {
  m_controller->startEdit(_row);
  checkEnableActions(selectedRows());
}

void LedgerWidget::keyPressEvent(QKeyEvent* _event) {
  switch (_event->key()) {
    case Qt::Key_Escape:
      if (!inEdit()) {
        selectionModel()->clear();
        _event->accept();
        return;
      }
      break;
    case Qt::Key_Return:
      if (m_controller->hasModifiedRow()) {
        commitAndCloseEditor();
        if (!tryToSubmit()) {
          _event->accept();
          return;
        }

        const int mainRow = currentIndex().parent().isValid()
                                ? currentIndex().parent().row()
                                : currentIndex().row();

        // If at end of table
        if (mainRow == m_controller->newTransactionRow()) {
          _event->accept();
          setCurrentIndex(
              m_controller->index(/* row    */ mainRow,
                                  /* column */ m_controller->col_date()));
          return;
        } else {
          _event->accept();
          selectionModel()->clearSelection();
          return;
        }
      }
      break;

    case Qt::Key_Tab:
    case Qt::Key_Backtab:
      moveField(_event->key() == Qt::Key_Tab ? 1 : -1);
      _event->accept();
      return;
  }  // switch end

  QTreeView::keyPressEvent(_event);
}

void LedgerWidget::mousePressEvent(QMouseEvent* _event) {
  m_dragCommand = QItemSelectionModel::NoUpdate;
  m_singleSelection = QModelIndex();
  const QModelIndex index = indexAt(_event->pos());
  const int mainRow =
      index.parent().isValid() ? index.parent().row() : index.row();

  // First, check if we are trying to to to a row other than the current row,
  // try to save the transaction if it is the case.
  if (m_controller->hasModifiedRow() &&
      (!index.isValid() || mainRow != m_controller->modifiedRow())) {
    commitAndCloseEditor();
    if (!tryToSubmit()) {
      _event->accept();
      return;
    }
    //            else if (row != -1)
    //            {
    //                select(Row(row);
    //            }
    //            else
    //            {
    //                selectionModel()->clear();
    //            }
  }

  // Look if we are clicking on a flag/cleared status column, in which case the
  // row should NOT be selected.
  if (_event->button() == Qt::LeftButton &&
      m_controller->doClickEdition(index)) {
    if (index.column() == m_controller->col_flag()) viewport()->update();
    _event->accept();
    return;
  }

  if (_event->button() == Qt::LeftButton && index.isValid() && !inEdit() &&
      mainRow != newTransactionRow() &&
      (_event->modifiers() == Qt::ControlModifier ||
       _event->modifiers() == Qt::NoModifier)) {
    const auto rows = selectedRows();
    if (_event->modifiers() == Qt::ControlModifier || rows.size() > 1) {
      // Keep the initial operation even if the drag crosses selected rows.
      m_dragCommand = rows.contains(mainRow) ? QItemSelectionModel::Deselect
                                             : QItemSelectionModel::Select;
    } else if (rows.size() == 1) {
      // A plain click replaces a single selection, but a drag extends it.
      m_singleSelection = m_controller->index(rows.first(), 0);
    }
  }

  QTreeView::mousePressEvent(_event);
}

QItemSelectionModel::SelectionFlags LedgerWidget::selectionCommand(
    const QModelIndex& index, const QEvent* event) const {
  if (m_dragCommand != QItemSelectionModel::NoUpdate && event) {
    if (event->type() == QEvent::MouseButtonPress)
      return m_dragCommand | QItemSelectionModel::Rows;
    if (event->type() == QEvent::MouseMove)
      return m_dragCommand | QItemSelectionModel::Rows | QItemSelectionModel::Current;
  }
  return QTreeView::selectionCommand(index, event);
}

bool LedgerWidget::isTransactionSelected(int row) const {
  const auto parent = m_controller->index(row, 0);
  if (selectionModel()->isSelected(parent)) return true;

  const int children = m_controller->rowCount(parent);
  for (int i = 0; i < children; ++i) {
    if (selectionModel()->isSelected(m_controller->index(i, 0, parent)))
      return true;
  }
  return false;
}

void LedgerWidget::setSelection(const QRect& rect,
                                QItemSelectionModel::SelectionFlags command) {
  if (m_dragCommand != QItemSelectionModel::Deselect ||
      !command.testFlag(QItemSelectionModel::Deselect)) {
    QTreeView::setSelection(rect, command);
    return;
  }

  // Deselect complete transactions even when a range ends inside a split.
  const auto bounds = rect.normalized();
  const int first = m_controller->mapToCacheRow(indexAt(bounds.topLeft()));
  const int last = m_controller->mapToCacheRow(indexAt(bounds.bottomRight()));
  if (first < 0 || last < first) return;
  QItemSelection range(m_controller->index(first, 0), m_controller->index(last, 0));
  for (int row = first; row <= last; ++row) {
    const auto parent = m_controller->index(row, 0);
    const int children = m_controller->rowCount(parent);
    if (children > 0)
      range.select(m_controller->index(0, 0, parent),
                   m_controller->index(children - 1, 0, parent));
  }
  selectionModel()->select(range, command);
}

void LedgerWidget::mouseReleaseEvent(QMouseEvent* _event) {
  if (_event && _event->button() == Qt::RightButton &&
      indexAt(_event->pos()).isValid()) {
    // Open popup menu
    m_transactionMenu->popup(mapToGlobal(_event->pos()));
  }

  QTreeView::mouseReleaseEvent(_event);
  if (m_dragCommand == QItemSelectionModel::Deselect) {
    // Single-transaction actions must target a remaining selected row.
    selectionModel()->setCurrentIndex(selectionModel()->selectedRows().value(0),
                                      QItemSelectionModel::NoUpdate);
  }
  m_dragCommand = QItemSelectionModel::NoUpdate;
  m_singleSelection = QModelIndex();
}

void LedgerWidget::mouseMoveEvent(QMouseEvent* _event) {
  QModelIndex index = indexAt(_event->pos());

  if (m_controller->canClickEdit(index)) {
    setCursor(Qt::PointingHandCursor);
  } else if (cursor().shape() == Qt::PointingHandCursor) {
    unsetCursor();
  }

  if (m_singleSelection.isValid() && (_event->buttons() & Qt::LeftButton) &&
      index.isValid() && m_controller->mapToCacheRow(index) !=
                             m_controller->mapToCacheRow(currentIndex())) {
    const bool remove = m_singleSelection.row() ==
                        m_controller->mapToCacheRow(currentIndex());
    m_dragCommand = remove ? QItemSelectionModel::Deselect
                           : QItemSelectionModel::Select;
    if (!remove) {
      // Qt replaces the current range on each move. Keep the original
      // transaction in the selection preceding that range.
      const auto selectRow = QItemSelectionModel::Select | QItemSelectionModel::Rows;
      selectionModel()->select(m_singleSelection, selectRow);
      selectionModel()->select(currentIndex(), selectRow);
    }
    m_singleSelection = QModelIndex();
  }
  QTreeView::mouseMoveEvent(_event);
}

bool LedgerWidget::edit(const QModelIndex& _index, EditTrigger _trigger,
                        QEvent* _event) {
  const int mainRow =
      _index.parent().isValid() ? _index.parent().row() : _index.row();

  if (m_controller->hasModifiedRow() &&
      mainRow != m_controller->modifiedRow()) {
    // Do not allow editing on cells that do not belong to the currently edited
    // row
    return false;
  }
  if (_trigger == DoubleClicked && (_index.flags() & Qt::ItemIsEditable)) {
    selectionModel()->setCurrentIndex(
        _index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  }
  if (QTreeView::edit(_index, _trigger, _event)) {
    m_lastEditedCell = _index;
    m_resumeCursor = -1;
    if (auto* selector =
            qobject_cast<AccountSelector*>(m_delegate->currentEditor())) {
      selector->completer()->popup()->installEventFilter(this);
      if (!_event) {
        selector->setFocus();
        selector->lineEdit()->selectAll();
      }
    }
    // We want to get in Edit mode just as the editor is loaded.
    m_controller->startEdit(mainRow);
    return true;
  } else {
    // QTreeView::edit returned false, so do we!
    return false;
  }
}

void LedgerWidget::selectionChanged(const QItemSelection& _selected,
                                    const QItemSelection& _deselected) {
  QSet<int> selRows, deselectRows;

  // Find unique (main) rows only (we will have num_col indices per row!)
  for (const QModelIndex& i : selectedIndexes()) {
    selRows.insert(i.parent().isValid() ? i.parent().row() : i.row());
  }

  for (const QModelIndex& i : _deselected.indexes()) {
    deselectRows.insert(i.parent().isValid() ? i.parent().row() : i.row());
  }

  if (m_controller->modifiedRow() != -1 &&
      !selRows.contains(m_controller->modifiedRow())) {
    // If we selected a row other than the currently edited row...

    // Try to save the changes
    if (!tryToSubmit()) return;
  }

  // Compute total for selected rows
  Amount tot = 0;

  for (int row : selRows) {
    tot += m_controller->totalForAccount(row);
  }

  QTreeView::selectionChanged(_selected, _deselected);
  // The delegate highlights every split, even when Qt only selects one row.
  viewport()->update();

  // Check actions
  checkEnableActions(selRows.values());

  if (deselectRows != selRows) {
    emit selectedRowsTotalChanged(tot);
    emit selectedRowsChanged(selRows.values());
  }

  // Paint the overlay
  //        if (!m_overlay)
  //        {
  //            m_overlay = new ControlOverlay(this);
  //        }

  //        if (currentIndex().row() >= 0)
  //        {

  //            QRect indexRect = visualRect(currentIndex());

  //            m_overlay->setFixedSize(300, indexRect.height());
  //            m_overlay->move(width() - 301, indexRect.bottom() +
  //            horizontalHeader()->height() + 3);
  //            //m_overlay->setVisible(true);
  //            m_overlay->setVisible(false);
  //        }
  //        else
  //        {
  //            m_overlay->setVisible(false);
  //        }
}

void LedgerWidget::checkEnableActions(const QList<int>& _selectedRows) {
  for (LedgerAction* a : m_basicActions) {
    a->action->setEnabled(a->onSelectionChanged(_selectedRows));
  }
  for (LedgerAction* a : m_extraActions) {
    a->action->setEnabled(a->onSelectionChanged(_selectedRows));
  }
}

void LedgerWidget::createTransactionMenu() {
  m_transactionMenu = new QMenu(this);

  auto addLedgerAction = [this](LedgerAction* ledgerAction) {
    QAction* action = ledgerAction->action;
    const QKeySequence key = action->shortcut();
    if (!key.isEmpty()) {
      // Keep single-letter shortcuts out of cell editors.
      const bool inEditor = key == QKeySequence(Qt::Key_Escape) ||
                            (key[0] & Qt::CTRL);
      action->setShortcutContext(inEditor ? Qt::WidgetWithChildrenShortcut
                                          : Qt::WidgetShortcut);
      action->setAutoRepeat(false);
      action->setIconText(tr("%1 (%2)").arg(
          action->iconText(), key.toString(QKeySequence::NativeText)));
      addAction(action);
    }
    m_transactionMenu->addAction(action);
  };

  for (LedgerAction* a : m_basicActions) addLedgerAction(a);

  m_transactionMenu->addSeparator();

  for (LedgerAction* a : m_extraActions) addLedgerAction(a);
}

bool LedgerWidget::tryToSubmit() {
  int wrongColumn;
  if (!m_controller->submitChanges(wrongColumn)) {
    // selectRow(oldOnes[0].row());

    QModelIndex idx =
        m_controller->index(/* row    */ m_controller->modifiedRow(),
                            /* column */ wrongColumn);

    activateCell(idx, true);
    return false;
  }

  return true;
}

void LedgerWidget::onRowsAdded() {
  QTimer::singleShot(1, this, SLOT(scrollToBottom()));
}

void LedgerWidget::createBasicActions() {
  auto askToContinue = [this]() {
    int ans = QMessageBox::question(
        this, tr("Save Changes"),
        tr("The current transaction has unsaved changes. Save it?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
        QMessageBox::Yes);

    switch (ans) {
      case QMessageBox::Yes:
        this->submitEdit();
        return true;
      case QMessageBox::No:
        return true;
      default:
        return false;
    }
  };

  auto askForDelete = [this]() {
    QList<int> rows = selectedRows();
    int num = rows.count();
    int numSchedules = 0;
    int numTransactions = 0;

    // Check if a selected row is the (empty) new transaction row
    for (int i : rows) {
      if (i == newTransactionRow()) {
        --num;
        break;
      } else if (m_controller->rowIsSchedule(i)) {
        ++numSchedules;
      } else {
        ++numTransactions;
      }
    }

    QStringList scheduleOptions;

    scheduleOptions << (numSchedules > 1 ? tr("Skip these occurrences")
                                         : tr("Skip this occurrence"));
    scheduleOptions << (numSchedules > 1
                            ? tr("Skip these occurrences and cancel all future "
                                 "occurences of the schedules")
                            : tr("Skip this occurrence and cancel all future "
                                 "occurences of the schedule"));
    scheduleOptions << (numSchedules > 1 ? tr("Cancel these schedules.")
                                         : tr("Cancel this schedule."));

    if (numTransactions > 0 && numSchedules == 0) {
      if (QMessageBox::question(
              this, tr("Delete Transaction"),
              num == 1 ? tr("Delete this transaction?")
                       : tr("Delete these %1 transactions?").arg(num),
              QMessageBox::Yes | QMessageBox::No,
              QMessageBox::No) == QMessageBox::Yes) {
        deleteSelected(DeleteScheduleAction::NoScheduleAction);
      }
    } else if (numTransactions == 0 && numSchedules > 0) {
      QString title =
          numSchedules > 0 ? tr("Delete Schedules") : tr("Delete Schedule");

      QString msg = tr("What would you like to do?");

      if (numSchedules > 1)
        msg += " " +
               tr("This action will be applied to all %1 selected schedules.")
                   .arg(numSchedules);

      int answer = OptionsDialog::askForOptions(Core::pixmap("trash"), title,
                                                msg, scheduleOptions, 0, this);

      if (answer != -1) {
        deleteSelected((DeleteScheduleAction)answer);
      }
    } else if (numTransactions > 0 && numSchedules > 0) {
      QString title = tr("Delete Selected Items");

      QString msg =
          tr("Would you like to delete the selected transaction(s), and apply "
             "one of the following options"
             "to the selected schedule(s)?");

      int answer = OptionsDialog::askForOptions(Core::pixmap("trash"), title,
                                                msg, scheduleOptions, 0, this);

      if (answer != -1) {
        deleteSelected((DeleteScheduleAction)answer);
      }
    }
  };

  auto askForReassign = [this]() {
    // No schedules may be reaassigned.
    for (int row : selectedRows()) {
      if (m_controller->rowIsSchedule(row)) {
        QMessageBox::warning(this, tr("Reassign Transactions"),
                             tr("Schedules may not be reassigned. Un-select "
                                "schedules before continuing."));
        return;
      } else if (qobject_cast<const InvestmentTransaction*>(
                     m_controller->transactionAtRow(row))) {
        QMessageBox::warning(
            this, tr("Reassign Transactions"),
            tr("Investment Transactions may not be reassigned. Un-select "
               "investment transactions before continuing."));
        return;
      }
    }

    int new_account_id = Constants::NO_ID;
    if (!FormSelectAccount::selectAccount(
            this, &new_account_id, tr("Select New Account"),
            {.typeFlags = AccountTypeFlags::Flag_AllButInvTrad})) {
      return;
    }

    if (new_account_id == m_controller->account()->id()) {
      return;
    }

    reassignSelected(new_account_id);
  };

  m_basicActions[BasicLedgerAction::NewTransaction] = new LedgerAction(
      new QAction(Core::icon("new-row"), tr("New &Transaction"), this), true,
      [this](const QList<int>&) { return m_account->isOpen(); },
      [this, askToContinue]() {
        if (!m_controller->hasModifiedRow() || askToContinue()) editNew();
      });

  m_basicActions[BasicLedgerAction::NewBillReminder] = new LedgerAction(
      new QAction(Core::icon("new-bill"), tr("New &Bill Reminder"), this), true,
      [this](const QList<int>&) { return m_account->isOpen(); },
      [this, askToContinue]() {
        if (!m_controller->hasModifiedRow() || askToContinue())
          editNewBillReminder();
      });

  m_basicActions[BasicLedgerAction::NewSchedule] = new LedgerAction(
      new QAction(Core::icon("new-schedule"), tr("New &Schedule"), this), true,
      [this](const QList<int>&) { return m_account->isOpen(); },
      [this, askToContinue]() {
        if (!m_controller->hasModifiedRow() || askToContinue())
          editNewSchedule();
      });

  m_basicActions[BasicLedgerAction::Edit] = new LedgerAction(
      new QAction(Core::icon("edit"), tr("&Edit"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               !rowIsLocked(rows.first());
      },
      [this, askToContinue]() {
        if (!m_controller->hasModifiedRow() || askToContinue()) editCurrent();
      });

  m_basicActions[BasicLedgerAction::Delete] = new LedgerAction(
      new QAction(Core::icon("trash"), tr("&Delete"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() >= 1 &&
               !rows.contains(newTransactionRow());
      },
      askForDelete);

  m_basicActions[BasicLedgerAction::Reassign] = new LedgerAction(
      new QAction(Core::icon("reassign"), tr("&Reassign"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() >= 1 &&
               !rows.contains(newTransactionRow());
      },
      askForReassign);

  m_basicActions[BasicLedgerAction::Duplicate] = new LedgerAction(
      new QAction(Core::icon("copy"), tr("D&uplicate"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               rows.first() != newTransactionRow() &&
               !rowIsLocked(rows.first());
      },
      [this]() { duplicateCurrent(); });

  // Extra actions

  LedgerAction* actEnter = new LedgerAction(
      new QAction(Core::icon("enter-modifications"), tr("En&ter"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               (m_controller->rowIsSchedule(rows.first()) ||
                m_controller->hasModifiedRow());
      },
      [this]() {
        if (m_controller->hasModifiedRow()) {
          submitEdit();
        } else  // Must be entering a schedule
        {
          enterSchedule();
        }
      });

  LedgerAction* actDiscard = new LedgerAction(
      new QAction(Core::icon("erase"), tr("&Cancel Edit"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               m_controller->hasModifiedRow();
      },
      [this]() { discardEdit(); });

  LedgerAction* actSchedule = new LedgerAction(
      new QAction(Core::icon("schedule"), tr("Sc&hedule"), this), true,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               !rowIsLocked(rows.first()) &&
               ((m_controller->hasModifiedRow() &&
                 m_controller->rowIsSchedule(rows.first())) ||
                (!m_controller->hasModifiedRow() &&
                 rows.first() != newTransactionRow()));
      },
      [this]() {
        m_controller->schedule(currentIndex(), m_delegate->lastUsedDate());
      });

  LedgerAction* actAttachments = new LedgerAction(
      new QAction(Core::icon("attachment"), tr("&Attachments"), this), false,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               !rowIsLocked(rows.first());
      },
      [this]() { m_controller->editAttachments(currentIndex()); });

  LedgerAction* actNote = new LedgerAction(
      new QAction(Core::icon("note"), tr("&Note"), this), false,
      [this](const QList<int>& rows) {
        return m_account->isOpen() && rows.count() == 1 &&
               !rowIsLocked(rows.first());
      },
      [this]() { m_controller->editNote(currentIndex()); });

  m_basicActions[BasicLedgerAction::NewTransaction]->action->setShortcut(
      Qt::Key_N);
  m_basicActions[BasicLedgerAction::NewSchedule]->action->setShortcut(Qt::Key_S);
  m_basicActions[BasicLedgerAction::Edit]->action->setShortcut(Qt::Key_E);
  m_basicActions[BasicLedgerAction::Delete]->action->setShortcut(Qt::Key_Delete);
  m_basicActions[BasicLedgerAction::Reassign]->action->setShortcut(Qt::Key_R);
  m_basicActions[BasicLedgerAction::Duplicate]->action->setShortcut(Qt::Key_D);
  actEnter->action->setShortcut(Qt::Key_Return);
  actDiscard->action->setShortcut(Qt::Key_Escape);
  actSchedule->action->setShortcut(Qt::Key_H);

  m_extraActions.insert(10, actEnter);
  m_extraActions.insert(20, actDiscard);
  m_extraActions.insert(30, actSchedule);
  m_extraActions.insert(100, actAttachments);
  m_extraActions.insert(200, actNote);
}

void LedgerWidget::saveColumnWidths() {
  //        QSettings settings;
  //        QStringList widths;

  //        for (int i = 0; i < model()->columnCount(); ++i)
  //        {
  //            widths << QString::number(columnWidth(i));
  //        }

  //        settings.setValue("Geometry/LedgerWidget/ColumnWidths",
  //        QVariant::fromValue<QList<int> >(widths));
}

bool LedgerWidget::inEdit() const { return m_controller->hasModifiedRow(); }

bool LedgerWidget::inNewEdit() const {
  return m_controller->hasModifiedRow() &&
         currentIndex().row() == m_controller->newTransactionRow();
}

QList<int> LedgerWidget::selectedRows() const {
  QSet<int> rows;

  // Find unique rows only (we will have num_col indices per row!)
  for (const QModelIndex& i : selectedIndexes()) {
    rows.insert(i.parent().isValid() ? i.parent().row() : i.row());
  }

  return rows.values();
}

int LedgerWidget::newTransactionRow() const {
  return m_controller->newTransactionRow();
}

void LedgerWidget::selectTransaction(int transactionId) {
  int row = m_controller->rowForTransaction(transactionId);
  if (row >= 0 && inEdit() && m_controller->modifiedRow() != row) {
    if (!askSaveDiscard()) return;
    // Saving a draft may reorder the ledger.
    row = m_controller->rowForTransaction(transactionId);
  }
  if (row < 0) {
    QMessageBox::warning(this, tr("Open Ledger"),
                         tr("This transaction is no longer in the ledger."));
    return;
  }
  const auto index = m_controller->index(row, m_controller->col_date());
  setFocus();
  selectionModel()->setCurrentIndex(
      index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  scrollTo(index, QAbstractItemView::PositionAtCenter);
}

bool LedgerWidget::rowIsLocked(int _row) const {
  return m_controller->rowIsLocked(_row);
}

bool LedgerWidget::rowIsSchedule(int _row) const {
  return m_controller->rowIsSchedule(_row);
}

void LedgerWidget::submitEdit() {
  commitAndCloseEditor();
  tryToSubmit();
}

void LedgerWidget::editSplit(SplitTarget target) {
  const QModelIndex current = currentIndex();
  const int row = m_controller->mapToCacheRow(current);
  if (row < 0 || selectedRows().size() != 1) return;

  // A shortcut can fire before the account completer accepts its suggestion.
  if (auto* selector =
          qobject_cast<AccountSelector*>(m_delegate->currentEditor())) {
    auto* popup = selector->completer()->popup();
    if (popup->isVisible()) {
      auto match = popup->currentIndex();
      if (!match.isValid() && popup->model()->rowCount() == 1)
        match = popup->model()->index(0, 0);
      if (match.isValid()) selector->setEditText(match.data().toString());
      if (!selector->currentText().isEmpty() && !selector->currentAccount())
        return;
      popup->hide();
    }
  }

  // Committing the cell may append a new empty split. Keep the transaction
  // in the edit buffer until the user explicitly finishes it.
  commitAndCloseEditor();
  if (target == SplitTarget::MakeSplit) m_controller->editSplits(current);
  if (m_controller->modifiedRow() != row) return;
  checkActions();

  const auto parent = m_controller->index(row, 0);
  const int count = m_controller->rowCount(parent);
  if (!count) return;
  const int transfer = m_controller->col_transfer();
  int child = count - 1;
  int column = transfer;
  if (target == SplitTarget::Previous || target == SplitTarget::Next) {
    const int pos = current.parent().isValid() ? current.row() : -1;
    child =
        qBound(-1, pos + (target == SplitTarget::Previous ? -1 : 1), count - 1);
    column = current.column();
  } else if (target == SplitTarget::MakeSplit) {
    // An amount entered before choosing an account leaves the first
    // counterpart incomplete even when a blank row already follows it.
    const auto first = m_controller->index(0, transfer, parent);
    if (first.data(Qt::EditRole).value<AccountCurrency>().first ==
        Constants::NO_ID)
      child = 0;
  }

  auto next = child < 0 ? m_controller->index(row, column)
                        : m_controller->index(child, column, parent);
  if (!(next.flags() & Qt::ItemIsEditable))
    next = m_controller->firstEditableIndex(next);
  activateCell(next, true);
}

void LedgerWidget::editCurrent() {
  if (selectedRows().count() == 1) {
    QModelIndex idx =
        m_controller->index(/* row */ currentIndex().parent().isValid()
                                ? currentIndex().parent().row()
                                : currentIndex().row(),
                            /* col */ m_controller->col_date());

    activateCell(idx, true);
  }
}

void LedgerWidget::editNew() {
  activateCell(m_controller->index(newTransactionRow(), m_controller->col_date()),
               true);
}

void LedgerWidget::editNewSchedule() {
  editNew();
  m_controller->editNewSchedule();
}

void LedgerWidget::editNewBillReminder() {
  editNew();
  m_controller->editNewBillReminder();
}

void LedgerWidget::commitAndCloseEditor() {
  if (auto* editor = m_delegate->currentEditor(); editor && editor->isVisible()) {
    commitData(editor);
    closeEditor(editor, QAbstractItemDelegate::NoHint);
  }
}

void LedgerWidget::noCommitCloseEditor() {
  if (m_delegate->currentEditor()) {
    closeEditor(m_delegate->currentEditor(), QAbstractItemDelegate::NoHint);
  }
}

void LedgerWidget::checkActions() { checkEnableActions(selectedRows()); }

void LedgerWidget::discardEdit() {
  noCommitCloseEditor();
  m_controller->discardChanges();
  selectionModel()->clearSelection();
}

void LedgerWidget::deleteSelected(DeleteScheduleAction _action) {
  if (inEdit()) {
    m_controller->discardChanges();
  }

  // We need to get the transaction IDs BEFORE deleting anything, otherwise
  // the rows might not represent the same transactions again...
  std::vector<int> selected_transactions;
  std::vector<QPair<int, QDate>> selected_schedules_instances;
  QHash<int, QDate> selected_schedules;

  for (int row : selectedRows()) {
    if (row == newTransactionRow()) {
      continue;
    } else if (m_controller->rowIsSchedule(row)) {
      auto item = m_controller->cacheItemAtRow(row);
      selected_schedules_instances.push_back(
          QPair<int, QDate>(item.schedule->id(), item.date()));

      if (!selected_schedules.contains(item.schedule->id())) {
        selected_schedules.insert(item.schedule->id(), item.date());
      } else if (selected_schedules[item.schedule->id()] > item.date()) {
        selected_schedules[item.schedule->id()] = item.date();
      }
    } else {
      selected_transactions.push_back(
          m_controller->transactionAtRow(row)->id());
    }
  }

  // Delete the transactions
  QStringList errors;
  for (int id : selected_transactions) {
    try {
      LedgerManager::instance()->removeTransaction(id);
    } catch (ModelException e) {
      errors << tr("Unable to delete transaction %1: %2")
                    .arg(id)
                    .arg(e.description());
    }
  }

  switch (_action) {
    case DeleteScheduleAction::DeleteSchedule:
      for (int id : selected_schedules.keys()) {
        try {
          ScheduleManager::instance()->remove(id);
        } catch (ModelException e) {
          errors << tr("Unable to delete schedule %1: %2")
                        .arg(id)
                        .arg(e.description());
        }
      }
      break;

    case DeleteScheduleAction::SkipCurrentAndFutureInstances:
      for (auto i = selected_schedules.begin(); i != selected_schedules.end();
           ++i) {
        try {
          Schedule* s = ScheduleManager::instance()->get(i.key());
          Recurrence r = s->recurrence();
          r.stops = true;
          r.lastDate = i.value().addDays(-1);
          s->setRecurrence(r);
        } catch (ModelException e) {
          errors << tr("Unable to delete future occurrences of the schedule "
                       "%1: %2")
                        .arg(i.key())
                        .arg(e.description());
        }
      }
      break;

    case DeleteScheduleAction::SkipInstance:
      for (const QPair<int, QDate>& pair : selected_schedules_instances) {
        try {
          Schedule* s = ScheduleManager::instance()->get(pair.first);
          s->cancelOccurrenceOf(pair.second);
        } catch (ModelException e) {
          errors
              << tr("Unable to delete occurrences of the schedule %1 on %2: %3")
                     .arg(pair.first)
                     .arg(pair.second.toString())
                     .arg(e.description());
        }
      }
      break;

    default:
      break;
  }
  if (!errors.empty()) {
    QMessageBox::warning(
        this, tr("Delete Transactions"),
        tr("The following errors occured:\n\n %1").arg(errors.join("\n")));
  }

  selectionModel()->clearSelection();
}

void LedgerWidget::reassignSelected(int new_account_id) {
  if (inEdit()) {
    m_controller->discardChanges();
  }

  std::vector<int> selected_transactions;
  for (int row : selectedRows()) {
    if (row == newTransactionRow() || m_controller->rowIsSchedule(row)) {
      continue;
    }
    selected_transactions.push_back(m_controller->transactionAtRow(row)->id());
  }

  const int ledger_account_id = m_controller->account()->id();
  QStringList errors;
  TransactionManager::instance()->reassignTransactions(
      selected_transactions, ledger_account_id, new_account_id, &errors);
  if (!errors.empty()) {
    QMessageBox::warning(
        this, tr("Reassign Transactions"),
        tr("The following errors occured:\n\n %1").arg(errors.join("\n")));
  }
}

void LedgerWidget::duplicateCurrent() {
  if (selectedRows().count() == 1 &&
      m_controller->duplicateTransaction(currentIndex(),
                                         m_delegate->lastUsedDate())) {
    QTimer::singleShot(1, this, SLOT(scrollToBottom()));
    editNew();
  }
}

void LedgerWidget::enterSchedule() {
  if (selectedRows().count() == 1) {
    m_controller->enterSchedule(currentIndex());
  }
}
}  // namespace KLib
