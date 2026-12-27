#include "managerwidget.h"

#include <KangarooLib/controller/currencycontroller.h>
#include <KangarooLib/controller/indexcontroller.h>
#include <KangarooLib/controller/institutioncontroller.h>
#include <KangarooLib/controller/payeecontroller.h>
#include <KangarooLib/controller/pricecontroller.h>
#include <KangarooLib/controller/securitycontroller.h>
#include <KangarooLib/model/currency.h>
#include <KangarooLib/model/institution.h>
#include <KangarooLib/model/modelexception.h>
#include <KangarooLib/model/payee.h>
#include <KangarooLib/model/pricemanager.h>
#include <KangarooLib/model/security.h>
#include <KangarooLib/ui/core.h>

#include <QAction>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include "formaddrate.h"
#include "formeditcurrency.h"
#include "formeditinstitutionpayee.h"
#include "formeditsecurity.h"
#include "formmerge.h"

using namespace KLib;

BetterTableView::BetterTableView(QWidget* _parent) : QTableView(_parent) {}

QList<int> BetterTableView::selectedRows() const {
  QSet<int> uniqueRows;

  for (QModelIndex i : selectedIndexes()) {
    uniqueRows.insert(i.row());
  }

  return uniqueRows.toList();
}

void BetterTableView::selectionChanged(const QItemSelection& _selected,
                                       const QItemSelection& _deselected) {
  QTableView::selectionChanged(_selected, _deselected);

  // Emit the row changed signal
  emit selectedRowsChanged(selectedRows());
}

ManagerWidget::ManagerWidget(ManageType _type, QWidget* _parent)
    : QWidget(_parent),
      m_type(_type),
      m_sortFilterProxyModel(nullptr),
      m_tableModel(nullptr),
      m_findBar(nullptr) {
  QLabel* lblPicture = new QLabel(this);
  QLabel* lblTitle = new QLabel(this);

  if (m_type != ManageType::Prices) {
    m_tableView = new BetterTableView(this);
    m_view = m_tableView;
  } else {
    m_treeView = new QTreeView(this);
    m_view = m_treeView;
  }
  QToolBar* bottomToolbar = new QToolBar(this);

  lblPicture->setFixedSize(48, 48);

  m_layout = new QVBoxLayout(this);
  QHBoxLayout* layoutTop = new QHBoxLayout();

  m_layout->setContentsMargins(0, 0, 0, 0);
  layoutTop->setContentsMargins(6, 6, 6, 0);

  layoutTop->addWidget(lblPicture);
  layoutTop->addWidget(lblTitle);

  m_layout->addLayout(layoutTop);

  m_layout->addWidget(m_view);
  m_layout->addWidget(bottomToolbar);

  QFont f;
  f.setPointSize(14);
  f.setBold(true);
  lblTitle->setFont(f);

  bottomToolbar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  bottomToolbar->setIconSize(QSize(24, 24));

  // Spacer for the toolbar
  QWidget* sep1 = new QWidget();
  sep1->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

  m_actAdd = bottomToolbar->addAction(Core::icon("new-row"), tr("New"), this,
                                      SLOT(add()));

  if (m_type != ManageType::Prices) {
    m_actEdit = bottomToolbar->addAction(Core::icon("edit"), tr("Edit"), this,
                                         SLOT(edit()));
  }

  if (m_type == ManageType::Institutions || m_type == ManageType::Payees) {
    m_actMerge = bottomToolbar->addAction(Core::icon("merge"), tr("Merge"),
                                          this, SLOT(merge()));
    m_actMerge->setEnabled(false);
  } else {
    m_actMerge = nullptr;
  }

  m_actDelete = bottomToolbar->addAction(Core::icon("trash"), tr("Delete"),
                                         this, SLOT(remove()));
  bottomToolbar->addWidget(sep1);
  m_actFind = bottomToolbar->addAction(Core::icon("find"), tr("Search"), this,
                                       SLOT(search()));
  m_actFind->setShortcut(QKeySequence::Find);

  // Deactivate edit and remove by default since no rows selected...
  m_actDelete->setEnabled(false);

  int largeCol = 0;

  if (m_type != ManageType::Prices) {
    m_sortFilterProxyModel = new QSortFilterProxyModel(this);

    m_sortFilterProxyModel->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_tableView->setModel(m_sortFilterProxyModel);
    m_tableView->setSortingEnabled(true);
    m_tableView->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);

    m_actEdit->setEnabled(false);
  }

  if (_type == ManageType::Securities) {
    m_tableView->horizontalHeader()->setSortIndicator(SecurityColumn::NAME,
                                                      Qt::AscendingOrder);
  }

  switch (_type) {
    case ManageType::Currencies:
      lblPicture->setPixmap(Core::pixmap("currency"));
      lblTitle->setText(tr("Currencies"));
      m_tableModel = new CurrencyController(this);
      m_sortFilterProxyModel->setSourceModel(m_tableModel);
      largeCol = CurrencyColumn::NAME;
      m_tableView->setColumnWidth(CurrencyColumn::CODE, 70);
      m_tableView->setColumnWidth(CurrencyColumn::SYMBOL, 70);
      break;

    case ManageType::Institutions:
      lblPicture->setPixmap(Core::pixmap("institution"));
      lblTitle->setText(tr("Institutions"));
      m_tableModel =
          new InstitutionController(InstitutionController::NoEmpty, this);
      m_sortFilterProxyModel->setSourceModel(m_tableModel);
      largeCol = InstitutionColumn::NAME;

      m_tableView->setColumnWidth(InstitutionColumn::COUNTRY, 100);
      m_tableView->setColumnWidth(InstitutionColumn::PHONE, 100);
      m_tableView->setColumnWidth(InstitutionColumn::FAX, 100);
      m_tableView->setColumnWidth(InstitutionColumn::CONTACT_NAME, 160);
      m_tableView->setColumnWidth(InstitutionColumn::WEBSITE, 160);
      m_tableView->setColumnWidth(InstitutionColumn::INSTITUTION_NUMBER, 140);
      m_tableView->setColumnWidth(InstitutionColumn::ROUTING_NUMBER, 140);

      break;

    case ManageType::Payees:
      lblPicture->setPixmap(Core::pixmap("payee"));
      lblTitle->setText(tr("Payees"));
      m_tableModel = new PayeeController(this);
      m_sortFilterProxyModel->setSourceModel(m_tableModel);
      largeCol = PayeeColumn::NAME;

      m_tableView->setColumnWidth(PayeeColumn::ADDRESS, 230);
      m_tableView->setColumnWidth(PayeeColumn::COUNTRY, 100);
      m_tableView->setColumnWidth(PayeeColumn::PHONE, 100);
      m_tableView->setColumnWidth(PayeeColumn::FAX, 100);
      m_tableView->setColumnWidth(PayeeColumn::CONTACT_NAME, 160);
      m_tableView->setColumnWidth(PayeeColumn::WEBSITE, 160);

      break;

    case ManageType::Securities:
      lblPicture->setPixmap(Core::pixmap("security"));
      lblTitle->setText(tr("Securities"));
      m_tableModel = new SecurityController(this);
      m_sortFilterProxyModel->setSourceModel(m_tableModel);
      largeCol = SecurityColumn::NAME;
      break;

    case ManageType::Indexes:
      lblPicture->setPixmap(Core::pixmap("index"));
      lblTitle->setText(tr("Indexes"));
      m_tableModel = new IndexController(this);
      m_sortFilterProxyModel->setSourceModel(m_tableModel);
      largeCol = IndexColumn::NAME;
      break;

    case ManageType::Prices:

      lblPicture->setPixmap(Core::pixmap("price"));
      lblTitle->setText(tr("Rates and Prices"));

      m_treeView->setModel(new PriceController(this));
      m_treeView->setColumnWidth(PriceColumn::PAIR, 300);
      m_treeView->setColumnWidth(PriceColumn::DATE, 200);

      m_treeView->expandToDepth(0);
      break;

    default:
      return;
  }

  if (m_type != ManageType::Prices) {
    m_tableView->horizontalHeader()->setSectionResizeMode(largeCol,
                                                          QHeaderView::Stretch);
    m_tableView->setSelectionBehavior(QAbstractItemView::SelectRows);

    m_tableView->verticalHeader()->hide();

    connect(m_tableView, SIGNAL(doubleClicked(QModelIndex)), this,
            SLOT(edit()));
    connect(m_tableView, SIGNAL(selectedRowsChanged(QList<int>)), this,
            SLOT(onSelectedRowsChanged(QList<int>)));
  } else {
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    connect(m_treeView->selectionModel(),
            SIGNAL(selectionChanged(QItemSelection, QItemSelection)), this,
            SLOT(onSelectionChangeTreeView()));
  }
}

void ManagerWidget::add() {
  switch (m_type) {
    case ManageType::Institutions: {
      FormEditInstitutionPayee formIns(
          FormEditInstitutionPayee::Edit_Institution, this);
      formIns.exec();
      break;
    }
    case ManageType::Payees: {
      FormEditInstitutionPayee formPayee(FormEditInstitutionPayee::Edit_Payee,
                                         this);
      formPayee.exec();
      break;
    }
    case ManageType::Currencies: {
      FormEditCurrency frmCur(nullptr, this);
      frmCur.exec();
      break;
    }
    case ManageType::Securities: {
      FormEditSecurity frmSec(FormEditSecurity::SecurityClass::Security,
                              nullptr, this);
      frmSec.exec();
      break;
    }
    case ManageType::Indexes: {
      FormEditSecurity frmSec(FormEditSecurity::SecurityClass::Index, nullptr,
                              this);
      frmSec.exec();
      break;
    }
    case ManageType::Prices: {
      FormAddRate frmPrice(this);

      // Preselect the pair corresponding to the current index if it is a pair
      // or a rate.
      QModelIndex index = m_treeView->currentIndex();

      if (index.isValid()) {
        PriceItem* i = static_cast<PriceItem*>(index.internalPointer());

        if (i->itemType == PriceItem::Exchange) {
          frmPrice.selectPair(i->pair);
        } else if (i->itemType == PriceItem::Rate) {
          frmPrice.selectPair(i->parent->pair);
        }
      }

      frmPrice.exec();
      break;
    }

    default:
      return;
  }
}

void ManagerWidget::remove() {
  QString title = tr("Confirm Delete"),
          noUndo = tr("<b>This action cannot be undone.</b>");
  try {
    if (m_type == ManageType::Prices) {
      QModelIndex index = m_treeView->currentIndex();

      if (index.isValid()) {
        PriceItem* i = static_cast<PriceItem*>(index.internalPointer());

        if (!i) {
          return;
        }

        auto from = [](ExchangePair* p) {
          if (p->isSecurity()) {
            return p->securityFrom()->name();
          } else {
            return CurrencyManager::instance()->get(p->from())->name();
          }
        };

        auto to = [](ExchangePair* p) {
          return CurrencyManager::instance()->get(p->to())->name();
        };

        if (i->itemType == PriceItem::Exchange) {
          if (QMessageBox::question(
                  this, title,
                  tr("Delete all rates from <b>%1</b> to <b>%2</b>?")
                          .arg(from(i->pair))
                          .arg(to(i->pair)) +
                      "<br><br>" + noUndo,
                  QMessageBox::Yes | QMessageBox::No,
                  QMessageBox::No) == QMessageBox::Yes) {
            PriceManager::instance()->remove(i->pair->from(), i->pair->to());
          }
        } else if (i->itemType == PriceItem::Rate) {
          PriceItem* pair = i->parent;

          if (QMessageBox::question(
                  this, title,
                  tr("Delete this rate: <b>%1</b> to <b>%2</b> on %3?")
                          .arg(from(pair->pair))
                          .arg(to(pair->pair))
                          .arg(i->date.toString(
                              Core::instance()->dateFormat())) +
                      "<br><br>" + noUndo,
                  QMessageBox::Yes | QMessageBox::No,
                  QMessageBox::No) == QMessageBox::Yes) {
            PriceManager::instance()
                ->get(pair->pair->from(), pair->pair->to())
                ->remove(i->date);
          }
        }
      }
    } else {
      QList<int> rows = m_tableView->selectedRows();

      if (!rows.count()) {
        return;
      }

      QVariantList ids;

      for (int row : rows) {
        ids << m_tableView->model()->data(m_tableView->model()->index(row, 0),
                                          Qt::UserRole);
      }

      // Check if all the indices can be removed
      if (m_type == ManageType::Currencies) {
        for (QVariant id : ids) {
          if (!CurrencyManager::instance()->get(id.toString())->canRemove()) {
            QMessageBox::information(this, tr("Delete Currency"),
                                     tr("The currency %1 cannot be deleted: it "
                                        "is in use in at least one account.")
                                         .arg(CurrencyManager::instance()
                                                  ->get(id.toString())
                                                  ->name()));
            return;
          }
        }
      } else if (m_type == ManageType::Securities) {
        for (QVariant id : ids) {
          if (!SecurityManager::instance()->get(id.toInt())->canRemove()) {
            QMessageBox::information(
                this, tr("Delete Security"),
                tr("The security %1 cannot be deleted: it is in use in at "
                   "least one account.")
                    .arg(SecurityManager::instance()->get(id.toInt())->name()));
            return;
          }
        }
      }

      QString msg;

      switch (m_type) {
        case ManageType::Currencies:
          if (ids.count() == 1) {
            msg = tr("Delete this currency: <b>%1?</b>")
                      .arg(CurrencyManager::instance()
                               ->get(ids[0].toString())
                               ->name());
          } else {
            msg = tr("Delete these %1 currencies?").arg(rows.count());
          }
          break;

        case ManageType::Institutions:
          if (ids.count() == 1) {
            msg = tr("Delete this institution: <b>%1</b>? <br><br>This action "
                     "will result in all "
                     "accounts with this institution set to "
                     "<i>No Institution</i>.")
                      .arg(InstitutionManager::instance()
                               ->get(ids[0].toInt())
                               ->name());
          } else {
            msg = tr("Delete these %1 institutions? <br><br>This action will "
                     "result in all "
                     "accounts with these institutions set to "
                     "<i>No Institution</i>.")
                      .arg(rows.count());
          }

          break;

        case ManageType::Payees:
          if (ids.count() == 1) {
            msg =
                tr("Delete this payee: <b>%1</b>? <br><br>This action will "
                   "result in all "
                   "transactions with this payee set to "
                   "<i>No Payee</i>.")
                    .arg(PayeeManager::instance()->get(ids[0].toInt())->name());
          } else {
            msg = tr("Delete these %1 payees? <br><br>This action will result "
                     "in all "
                     "transactions with these payees set to "
                     "<i>No Payee</i>.")
                      .arg(rows.count());
          }

          break;

        case ManageType::Securities:
          if (ids.count() == 1) {
            msg = tr("Delete this security: <b>%1</b>?")
                      .arg(SecurityManager::instance()
                               ->get(ids[0].toInt())
                               ->name());
          } else {
            msg = tr("Delete these %1 securities?").arg(rows.count());
          }

          break;

        case ManageType::Indexes:
          if (ids.count() == 1) {
            msg = tr("Delete this index: <b>%1</b>?")
                      .arg(SecurityManager::instance()
                               ->get(ids[0].toInt())
                               ->name());
          } else {
            msg = tr("Delete these %1 indexes?").arg(rows.count());
          }

          break;

        default:
          return;
      }

      if (QMessageBox::question(this, title, msg + "<br><br>" + noUndo,
                                QMessageBox::Yes | QMessageBox::No,
                                QMessageBox::No) == QMessageBox::Yes) {
        switch (m_type) {
          case ManageType::Currencies:
            for (QVariant id : ids) {
              CurrencyManager::instance()->remove(id.toString());
            }
            break;

          case ManageType::Institutions:
            for (QVariant id : ids) {
              InstitutionManager::instance()->remove(id.toInt());
            }
            break;

          case ManageType::Payees:
            for (QVariant id : ids) {
              PayeeManager::instance()->remove(id.toInt());
            }
            break;

          case ManageType::Securities:
          case ManageType::Indexes:
            for (QVariant id : ids) {
              SecurityManager::instance()->remove(id.toInt());
            }
            break;

          default:
            return;
        }
      }
    }
  } catch (ModelException e) {
    QMessageBox::warning(
        this, tr("Delete"),
        tr("An error has occured while processing the request:\n\n%1")
            .arg(e.description()));
  }
}

void ManagerWidget::edit() {
  if (m_type != ManageType::Prices) {
    if (m_tableView->currentIndex().row() < 0) {
      return;
    }

    QVariant id =
        m_tableView->model()->data(m_tableView->currentIndex(), Qt::UserRole);

    switch (m_type) {
      case ManageType::Institutions: {
        FormEditInstitutionPayee formIns(
            InstitutionManager::instance()->get(id.toInt()), this);
        formIns.exec();
        break;
      }
      case ManageType::Payees: {
        FormEditInstitutionPayee formPayee(
            PayeeManager::instance()->get(id.toInt()), this);
        formPayee.exec();
        break;
      }
      case ManageType::Currencies: {
        FormEditCurrency frmCur(CurrencyManager::instance()->get(id.toString()),
                                this);
        frmCur.exec();
        break;
      }
      case ManageType::Securities: {
        FormEditSecurity frmSec(FormEditSecurity::SecurityClass::Security,
                                SecurityManager::instance()->get(id.toInt()),
                                this);
        frmSec.exec();
        break;
      }
      case ManageType::Indexes: {
        FormEditSecurity frmSec(FormEditSecurity::SecurityClass::Index,
                                SecurityManager::instance()->get(id.toInt()),
                                this);
        frmSec.exec();
        break;
      }
      default:
        break;
    }
  }
}

namespace {
class ManagerSearchDelegate : public QStyledItemDelegate {
 public:
  ManagerSearchDelegate(QAbstractItemView* view, QLineEdit* input,
                        QHBoxLayout* bar)
      : QStyledItemDelegate(input), m_view(view), m_input(input) {
    m_count = new QLabel;
    m_previous = new QToolButton;
    m_next = new QToolButton;
    m_previous->setFocusPolicy(Qt::TabFocus);
    m_next->setFocusPolicy(Qt::TabFocus);
    m_previous->setText(ManagerWidget::tr("Previous"));
    m_next->setText(ManagerWidget::tr("Next"));
    bar->addWidget(m_count);
    bar->addWidget(m_previous);
    bar->addWidget(m_next);

    connect(input, &QLineEdit::textChanged, this,
            &ManagerSearchDelegate::refresh);
    connect(input, &QLineEdit::returnPressed, this, [this] { move(1); });
    connect(m_previous, &QToolButton::clicked, this, [this] { move(-1); });
    connect(m_next, &QToolButton::clicked, this, [this] { move(1); });

    // Search the view model so navigation always follows the visible sort
    // order.
    auto* model = view->model();
    auto changed = [this] {
      if (m_view->itemDelegate() == this && !m_input->text().isEmpty())
        refresh();
    };
    connect(model, &QAbstractItemModel::layoutChanged, this, changed);
    connect(model, &QAbstractItemModel::modelReset, this, changed);
    connect(model, &QAbstractItemModel::dataChanged, this, changed);
    connect(model, &QAbstractItemModel::rowsInserted, this, changed);
    // Managers finish removing their backing data after the removal signal.
    connect(model, &QAbstractItemModel::rowsRemoved, this, changed,
            Qt::QueuedConnection);
    refresh();
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    const QString query = m_input->text();
    const QString value = index.data().toString();
    int pos =
        query.isEmpty() ? -1 : value.indexOf(query, 0, Qt::CaseInsensitive);
    if (pos < 0) {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }

    // Let the style paint the selection, icon and focus frame. Draw the text
    // separately so every occurrence can have its own background.
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    QStyle* style = m_view->style();
    QRect rect =
        style->subElementRect(QStyle::SE_ItemViewItemText, &opt, m_view);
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

    if (rect.isEmpty()) return;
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
    if (m_current >= 0 && m_matches[m_current].first == index) {
      // Keep the active occurrence visible even in a narrow column.
      const int end = m_matches[m_current].second + query.size();
      x -= qMax<qreal>(0, line.cursorToX(end) - rect.width());
    }
    text.draw(painter,
              QPointF(x, rect.top() + (rect.height() - line.height()) / 2),
              highlights);
    painter->restore();
  }

 private:
  void collectMatches(const QModelIndex& parent, const QString& query) {
    auto* model = m_view->model();
    const int columns = model->columnCount(parent);
    const int rows = model->rowCount(parent);
    for (int row = 0; row < rows; ++row) {
      for (int column = 0; column < columns; ++column) {
        const QModelIndex index = model->index(row, column, parent);
        const QString value = index.data().toString();
        int pos = 0;
        while ((pos = value.indexOf(query, pos, Qt::CaseInsensitive)) >= 0) {
          m_matches.append(qMakePair(index, pos));
          pos += query.size();
        }
      }
      const QModelIndex child = model->index(row, 0, parent);
      if (model->hasChildren(child)) collectMatches(child, query);
    }
  }

  void refresh() {
    m_matches.clear();
    m_current = -1;
    const QString query = m_input->text();
    if (!query.isEmpty()) collectMatches(m_view->rootIndex(), query);
    m_previous->setEnabled(m_matches.size() > 1);
    m_next->setEnabled(m_matches.size() > 1);
    if (m_matches.isEmpty()) {
      m_count->setText(query.isEmpty() ? QString()
                                       : ManagerWidget::tr("No matches"));
      if (!query.isEmpty()) m_view->selectionModel()->clear();
      m_view->viewport()->update();
    } else {
      move(1);
    }
  }

  void move(int step) {
    if (m_matches.isEmpty()) return;
    m_current = (m_current + step + m_matches.size()) % m_matches.size();
    const QModelIndex index = m_matches[m_current].first;
    // QTreeView::scrollTo expands the ancestors of a collapsed match.
    m_view->selectionModel()->setCurrentIndex(
        index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_view->scrollTo(index);
    m_view->viewport()->update();
    m_count->setText(
        ManagerWidget::tr("%1 of %2").arg(m_current + 1).arg(m_matches.size()));
  }

  QAbstractItemView* m_view;
  QLineEdit* m_input;
  QLabel* m_count;
  QToolButton* m_previous;
  QToolButton* m_next;
  QVector<QPair<QModelIndex, int>> m_matches;  // Cell and text offset.
  int m_current = -1;
};
}  // namespace

void ManagerWidget::search() {
  if (m_findBar) {
    m_findBar->setFocus();
    return;
  }
  m_findBar = new QWidget(this);

  QHBoxLayout* layout = new QHBoxLayout(m_findBar);
  layout->setContentsMargins(0, 0, 0, 0);

  QLineEdit* txtSearch = new QLineEdit(m_findBar);
  QToolButton* btnClose = new QToolButton(m_findBar);

  btnClose->setAutoRaise(true);

  QAction* actClose =
      new QAction(Core::icon("close"), tr("Close search"), m_findBar);
  actClose->setShortcut(Qt::Key_Escape);
  actClose->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  addAction(actClose);
  btnClose->setDefaultAction(actClose);

  layout->addWidget(btnClose);
  layout->addWidget(txtSearch);

  m_findBar->setFocusProxy(txtSearch);
  txtSearch->setPlaceholderText(tr("Search all columns"));
  txtSearch->setClearButtonEnabled(true);
  m_previousDelegate = m_view->itemDelegate();
  m_view->setItemDelegate(new ManagerSearchDelegate(m_view, txtSearch, layout));

  connect(actClose, &QAction::triggered, this, &ManagerWidget::doneSearch);

  m_layout->insertWidget(m_layout->count() - 1, m_findBar);
  m_findBar->show();
  txtSearch->setFocus();
}

void ManagerWidget::doneSearch() {
  if (!m_findBar) {
    return;
  }
  m_view->setItemDelegate(m_previousDelegate);
  m_view->setFocus();
  m_view->viewport()->update();
  m_findBar->hide();
  m_layout->removeWidget(m_findBar);
  m_findBar->deleteLater();
  m_findBar = nullptr;
}

void ManagerWidget::merge() {
  switch (m_type) {
    case ManageType::Institutions:
    case ManageType::Payees: {
      // Get the list of ids
      QList<int> rows = m_tableView->selectedRows();

      QSet<int> ids;

      for (int row : rows) {
        ids.insert(m_tableView->model()
                       ->data(m_tableView->model()->index(row, 0), Qt::UserRole)
                       .toInt());
      }

      if (ids.count() < 2) return;

      FormMerge frmMerge(ids, m_type, this);
      frmMerge.exec();
      break;
    }
    default:
      return;
  }
}

void ManagerWidget::onSelectedRowsChanged(QList<int> _rows) {
  // Activate actions given selected rows...
  m_actEdit->setEnabled(_rows.count() == 1);
  m_actDelete->setEnabled(_rows.count());

  if (m_actMerge) {
    m_actMerge->setEnabled(_rows.count() > 1);
  }
}

void ManagerWidget::onSelectionChangeTreeView() {
  QModelIndex index = m_treeView->currentIndex();
  bool enable = false;

  if (index.isValid()) {
    PriceItem* i = static_cast<PriceItem*>(index.internalPointer());

    enable = i && (i->itemType == PriceItem::Exchange ||
                   i->itemType == PriceItem::Rate);
  }

  m_actDelete->setEnabled(enable);
}

unsigned int qHash(ManageType _key, unsigned int seed) {
  return qHash((int)_key, seed);
}
