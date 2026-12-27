#include "formpayeetransactions.h"

#include <KangarooLib/model/account.h>
#include <KangarooLib/model/currency.h>
#include <KangarooLib/model/payee.h>
#include <KangarooLib/model/transactionmanager.h>
#include <KangarooLib/ui/core.h>
#include <KangarooLib/ui/widgets/itemviewsearchbar.h>

#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QShortcut>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

using namespace KLib;

namespace {
enum Column {
  Date,
  Number,
  AccountName,
  Memo,
  AmountColumn,
  Open,
  ColumnCount
};

QList<Account*> ledgersFor(const Transaction* transaction) {
  QList<Account*> accounts;
  for (const auto& split : transaction->splits()) {
    auto* account = Account::getTopLevel()->account(split.idAccount);
    if (account && account->ledger() &&
        account->type() != AccountType::TRADING &&
        !accounts.contains(account)) {
      accounts.append(account);
    }
  }
  // Prefer the bank or card ledger over the income/expense category.
  std::stable_partition(accounts.begin(), accounts.end(), [](Account* account) {
    const int type = Account::generalType(account->type());
    return type == AccountType::ASSET || type == AccountType::LIABILITY;
  });
  return accounts;
}

QString accountAmount(const Transaction* transaction, const Account* account) {
  // Aggregate repeated splits without converting foreign amounts at today's
  // rate.
  const auto totals = transaction->totalFor(account->id());
  QStringList amounts;
  for (auto it = totals.begin(); it != totals.end(); ++it) {
    const auto amount = it.value().abs();
    if (it.key().isEmpty()) {
      amounts << account->formatAmount(amount);
    } else {
      auto* currency = CurrencyManager::instance()->get(it.key());
      amounts << it.key() + " " +
                     amount.toPrecision(currency->precision()).toString();
    }
  }
  amounts.sort();
  return amounts.join(", ");
}
}  // namespace

FormPayeeTransactions::FormPayeeTransactions(const Payee* payee,
                                             QWidget* parent)
    : CAMSEGDialog(DialogWithPicture, CloseButton, parent) {
  setPicture(Core::pixmap("payee"));
  setBothTitles(tr("Transactions for %1").arg(payee->name()));
  auto* layout = new QVBoxLayout(centralWidget());

  QList<const Transaction*> transactions;
  for (const auto* transaction :
       TransactionManager::instance()->transactions()) {
    if (transaction->idPayee() == payee->id()) transactions.append(transaction);
  }
  if (transactions.isEmpty()) {
    layout->addWidget(new QLabel(tr("No transactions for this payee.")));
    return;
  }
  std::sort(transactions.begin(), transactions.end(),
            [](const Transaction* a, const Transaction* b) {
              if (a->date() != b->date()) return a->date() > b->date();
              return a->id() > b->id();
            });

  auto* table = new QTableWidget(transactions.size(), ColumnCount);
  layout->addWidget(table);
  table->setHorizontalHeaderLabels({tr("Date"), tr("No."), tr("Account"),
                                    tr("Memo"), tr("Amount"), QString()});
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setAlternatingRowColors(true);
  table->verticalHeader()->hide();
  table->horizontalHeader()->setSectionResizeMode(
      QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(AccountName,
                                                  QHeaderView::Stretch);
  table->horizontalHeader()->setSectionResizeMode(Memo, QHeaderView::Stretch);
  resize(1200, 720);

  const QString dateFormat = Core::instance()->dateFormat();
  for (int row = 0; row < transactions.size(); ++row) {
    const auto* transaction = transactions[row];
    auto put = [table, row](int column, const QString& text) {
      auto* item = new QTableWidgetItem(text);
      item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
      item->setToolTip(text);
      table->setItem(row, column, item);
      return item;
    };
    auto* date = put(Date, transaction->date().toString(dateFormat));
    date->setData(Qt::UserRole, transaction->date());
    date->setData(Qt::UserRole + 1, transaction->isFlagged());
    if (transaction->isFlagged()) date->setIcon(Core::icon("flag-red-16"));
    put(Number, transaction->no());
    put(Memo, transaction->autoMemo());
    const auto accounts = ledgersFor(transaction);
    if (accounts.isEmpty()) {
      put(AccountName, tr("Ledger unavailable"));
      continue;
    }

    const auto* account = accounts.first();
    const int id = transaction->id();
    const QString path = Account::getTopLevel()->getPath(account->id());
    put(AccountName, path);
    put(AmountColumn, accountAmount(transaction, account))
        ->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto* button = new QToolButton(table);
    button->setText(tr("Open Ledger"));
    button->setToolTip(tr("Show this transaction in %1").arg(path));
    connect(button, &QToolButton::clicked, this,
            [this, id, accountId = account->id()] { choose(accountId, id); });
    if (accounts.size() > 1) {
      auto* menu = new QMenu(button);
      for (auto* other : accounts) {
        const QString name = Account::getTopLevel()->getPath(other->id());
        menu->addAction(
            QString(name).replace("&", "&&"), this,
            [this, id, accountId = other->id()] { choose(accountId, id); });
      }
      button->setMenu(menu);
      button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    table->setCellWidget(row, Open, button);
  }
  auto* search = new ItemViewSearchBar(table, centralWidget());
  search->setDateColumn(Date, dateFormat);
  search->setFlagColumn(Date, Qt::UserRole + 1);
  search->setExcludedColumns({Open});
  search->installHighlightDelegate();
  layout->addWidget(search);

  auto* find = new QPushButton(Core::icon("find"), tr("Search"), this);
  auto* shortcut = new QShortcut(QKeySequence::Find, this);
  connect(shortcut, &QShortcut::activated, search, &ItemViewSearchBar::open);
  find->setAutoDefault(false);
  addButton(find, 0, AtLeft);
  connect(find, &QPushButton::clicked, search, &ItemViewSearchBar::open);
  // Return advances the search or opens the selected transaction.
  m_btnClose->setAutoDefault(false);
  m_btnClose->setDefault(false);

  auto openRow = [table](int row) {
    if (auto* button = qobject_cast<QToolButton*>(table->cellWidget(row, Open)))
      button->click();
  };
  connect(table, &QTableWidget::cellDoubleClicked, this, openRow);
  for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
    auto* shortcut = new QShortcut(key, table);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this,
            [table, openRow] { openRow(table->currentRow()); });
  }
  table->setCurrentCell(0, Date);
  table->setFocus();
}

void FormPayeeTransactions::choose(int accountId, int transactionId) {
  m_accountId = accountId;
  m_transactionId = transactionId;
  accept();
}
