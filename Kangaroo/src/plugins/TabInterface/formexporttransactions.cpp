#include "formexporttransactions.h"

#include <KangarooLib/controller/ledger/ledgercontroller.h>
#include <KangarooLib/model/account.h>
#include <KangarooLib/model/payee.h>
#include <KangarooLib/ui/core.h>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMimeData>
#include <QPushButton>
#include <QSet>
#include <QTabBar>
#include <QTextEdit>
#include <QVBoxLayout>

using namespace KLib;

namespace {
enum Format { Table, Text, Csv };

struct ExportLine {
  QDate date;
  QString number, payee, memo, otherAccount, unit;
  Amount amount;
  bool detail = false;
};

QString csvField(QString value) {
  // Keep user-entered text from being interpreted as a spreadsheet formula.
  const QString trimmed = value.trimmed();
  if (!trimmed.isEmpty() && QString("=+-@").contains(trimmed.front()))
    value.prepend("'");
  return '"' + value.replace('"', "\"\"") + '"';
}

QString tableRow(const QStringList& fields, bool emphasis,
                 const QSet<int>& numericColumns, bool continuation = false,
                 bool continues = false) {
  QString html = emphasis ? "<tr bgcolor=\"#e4edf5\">" : "<tr>";
  for (int i = 0; i < fields.size(); ++i) {
    html += "<td style=\"border:1px solid #9eabb7;";
    if (continuation) html += "border-top:none;";
    if (continues) html += "border-bottom:none;";
    html += numericColumns.contains(i) ? "\" align=\"right\">" : "\">";
    const QString text = fields[i].toHtmlEscaped().replace("\n", "<br>");
    html += emphasis ? "<b>" + text + "</b>" : text;
    html += "</td>";
  }
  return html + "</tr>";
}

QString csvNumber(const Amount& amount) {
  // Use a decimal point and no grouping, retaining the original precision.
  const QLocale locale;
  return amount.toString()
      .remove(locale.groupSeparator())
      .replace(locale.decimalPoint(), '.');
}
}  // namespace

FormExportTransactions::FormExportTransactions(const LedgerController* ledger,
                                               const QList<int>& rows,
                                               QWidget* parent)
    : CAMSEGDialog(DialogWithPicture, CloseButton, parent) {
  setPicture(Core::pixmap("document-export"));
  setBothTitles(tr("Export transactions"));
  resize(1080, 650);

  const auto* account = ledger->account();
  const QString name = Account::getTopLevel()->getPath(account->id());
  QVector<ExportLine> lines;
  QMap<QString, Amount> totals;
  bool hasSplits = false;

  for (int row : rows) {
    const auto* transaction = ledger->transactionAtRow(row);
    const auto date =
        ledger->index(row, ledger->col_date()).data(Qt::UserRole).toDate();
    QString payee;
    if (transaction->idPayee() != Constants::NO_ID)
      payee = PayeeManager::instance()->get(transaction->idPayee())->name();

    QStringList memo;
    if (ledger->rowIsSchedule(row)) memo << tr("Scheduled");
    if (ledger->col_action() >= 0)
      memo << ledger->index(row, ledger->col_action()).data().toString();
    if (!transaction->autoMemo().isEmpty()) memo << transaction->autoMemo();

    // Snapshot each transaction once. Only the first line carries its date
    // and transaction fields. Counterpart splits never contribute to totals.
    QVector<ExportLine> transfers;
    for (const auto& split : transaction->splits()) {
      if (split.idAccount == account->id()) continue;
      auto* other = Account::getTopLevel()->account(split.idAccount);
      if (!other || other->type() == AccountType::TRADING) continue;
      transfers.append(
          {{},
           {},
           {},
           split.memo,
           Account::getTopLevel()->getPath(split.idAccount),
           split.currency.isEmpty() ? tr("Shares") : split.currency,
           split.amount,
           true});
    }

    const auto amounts = transaction->totalFor(account->id());
    ExportLine main;
    main.date = date;
    main.number = transaction->no();
    main.payee = payee;
    main.memo = memo.join(" — ");
    if (transfers.size() == 1)
      main.otherAccount = transfers.first().otherAccount;
    else if (transfers.size() > 1)
      main.otherAccount = name;
    for (auto it = amounts.begin(); it != amounts.end(); ++it) {
      const QString unit = it.key().isEmpty() ? tr("Shares") : it.key();
      const Amount amount =
          Account::negativeDebits(account->type()) ? -it.value() : it.value();
      totals[unit] += amount;
      main.unit = unit;
      main.amount = amount;
      lines.append(main);
      main = {};
    }
    if (transfers.size() > 1) {
      hasSplits = true;
      lines += transfers;
    }
  }

  auto* layout = new QVBoxLayout(centralWidget());
  auto* format = new QTabBar;
  format->setExpanding(false);
  format->addTab(tr("Formatted table (HTML)"));
  format->addTab(tr("Readable text"));
  format->addTab(tr("CSV"));
  layout->addWidget(format);

  auto* options = new QHBoxLayout;
  auto* dateFormat = new QComboBox;
  dateFormat->addItem(tr("Automatic"));
  dateFormat->addItem(tr("US (MM/DD/YYYY)"), "MM/dd/yyyy");
  dateFormat->addItem(tr("Day first (DD/MM/YYYY)"), "dd/MM/yyyy");
  dateFormat->addItem(tr("ISO (YYYY-MM-DD)"), "yyyy-MM-dd");
  dateFormat->addItem(tr("Month name (Jan 2, 2026)"), "MMM d, yyyy");
  dateFormat->setCurrentIndex(dateFormat->count() - 1);
  auto* dateLabel = new QLabel(tr("&Date format"));
  dateLabel->setBuddy(dateFormat);
  options->addWidget(dateLabel);
  options->addWidget(dateFormat);
  options->addSpacing(16);
  auto* detail = new QCheckBox(tr("Show transaction detail"));
  auto* number = new QCheckBox(tr("Show No."));
  auto* currency = new QCheckBox(tr("Show currency"));
  auto* total = new QCheckBox(tr("Show total"));
  detail->setToolTip(
      tr("Show the transfer account or split lines for "
         "each transaction. Only this account contributes to totals."));
  total->setToolTip(
      tr("Show a total per currency in text and formatted tables. "
         "CSV contains transaction data only."));
  total->setChecked(true);
  options->addWidget(detail);
  options->addWidget(number);
  options->addWidget(currency);
  options->addWidget(total);
  options->addStretch();
  layout->addLayout(options);
  auto* preview = new QTextEdit;
  preview->setReadOnly(true);
  layout->addWidget(preview);
  layout->addWidget(
      new QLabel(tr("Selected transactions: %1").arg(rows.size())), 0,
      Qt::AlignRight);
  auto* copy = new QPushButton(Core::icon("copy"), tr("&Copy"));
  auto* copied = new QLabel(tr("Copied to clipboard"));
  copied->hide();
  addButton(copy, 0, AtLeft);
  addButton(copied, 1, AtLeft);

  const auto ledgerFormat = ledger->dateFormat();
  auto refresh = [=, this] {
    copied->hide();
    const int mode = format->currentIndex();
    const bool details = detail->isChecked();
    const bool showNumber = number->isChecked();
    const bool showSplits = details && hasSplits;
    const bool showUnit = currency->isChecked();
    const bool showTotal = mode != Csv && total->isChecked();
    total->setEnabled(mode != Csv);
    const QString defaultDate = mode == Csv ? "yyyy-MM-dd" : ledgerFormat;
    dateFormat->setItemText(0, tr("Automatic (%1)").arg(defaultDate));
    const QString pattern = dateFormat->currentIndex() == 0
                                ? defaultDate
                                : dateFormat->currentData().toString();

    QStringList headers = {tr("Date")};
    if (showNumber) headers << tr("No.");
    headers << tr("Payee") << tr("Memo");
    if (details) headers << tr("Transfer");
    QSet<int> numericColumns;
    if (showSplits) {
      numericColumns.insert(headers.size());
      headers << tr("Split amount");
    }
    const int amountColumn = headers.size();
    numericColumns.insert(amountColumn);
    headers << tr("Amount");
    if (showUnit) headers << tr("Currency");

    QStringList text;
    m_html.clear();
    if (mode == Csv) {
      QStringList csvHeaders = {csvField(tr("Account"))};
      for (const auto& header : headers) csvHeaders << csvField(header);
      text << csvHeaders.join(',');
    } else if (mode == Table) {
      m_html =
          "<table cellspacing=\"0\" cellpadding=\"6\" "
          "style=\"border-collapse:collapse\">";
      m_html += tableRow(headers, true, numericColumns);
    }

    for (int i = 0; i < lines.size(); ++i) {
      const auto& line = lines.at(i);
      if (line.detail && !details) continue;
      const QString date = line.date.toString(pattern);
      const QString amount =
          mode == Csv ? csvNumber(line.amount) : line.amount.toString();
      QStringList fields = {date};
      if (showNumber) fields << line.number;
      fields << line.payee << line.memo;
      if (details) fields << line.otherAccount;
      if (showSplits) fields << (line.detail ? amount : QString());
      fields << (line.detail ? QString() : amount);
      if (showUnit) fields << line.unit;

      if (mode == Csv) {
        QStringList record = {csvField(name)};
        for (int i = 0; i < fields.size(); ++i)
          record << (numericColumns.contains(i) ? fields[i]
                                                : csvField(fields[i]));
        text << record.join(',');
        continue;
      }
      if (mode == Table) {
        const bool continues =
            details && i + 1 < lines.size() && lines.at(i + 1).detail;
        m_html +=
            tableRow(fields, false, numericColumns, line.detail, continues);
      }
      QStringList parts;
      if (!date.isEmpty()) parts << date;
      if (showNumber && !line.number.isEmpty()) parts << "#" + line.number;
      if (!line.payee.isEmpty()) parts << line.payee;
      if (!line.memo.isEmpty()) parts << line.memo;
      if (details && !line.otherAccount.isEmpty()) parts << line.otherAccount;
      parts << amount;
      if (showUnit) parts << line.unit;
      text << (line.detail ? "    " : "") + parts.join("  ·  ");
    }

    if (showTotal) {
      text << QString();
      for (auto it = totals.begin(); it != totals.end(); ++it) {
        const QString amount = it.value().toString();
        const QString unit = showUnit ? it.key() : QString();
        text << tr("Total: %1").arg(showUnit ? amount + " " + unit : amount);
        if (mode == Table) {
          QStringList footer = {tr("Total")};
          while (footer.size() < amountColumn) footer << QString();
          footer << amount;
          if (showUnit) footer << unit;
          m_html += tableRow(footer, true, numericColumns);
        }
      }
    }
    m_text = text.join(mode == Csv ? "\r\n" : "\n");
    preview->setFont(mode == Csv
                         ? QFontDatabase::systemFont(QFontDatabase::FixedFont)
                         : font());
    preview->setLineWrapMode(mode == Csv ? QTextEdit::NoWrap
                                         : QTextEdit::WidgetWidth);
    if (mode == Table) {
      m_html += "</table>";
      preview->setHtml(m_html);
    } else {
      preview->setPlainText(m_text);
    }
  };
  connect(format, &QTabBar::currentChanged, this, refresh);
  connect(dateFormat, qOverload<int>(&QComboBox::currentIndexChanged), this,
          refresh);
  for (auto* option : {detail, number, currency, total})
    connect(option, &QCheckBox::toggled, this, refresh);
  refresh();
  connect(copy, &QPushButton::clicked, this, [this, format, copied] {
    auto* data = new QMimeData;
    data->setText(m_text);
    if (format->currentIndex() == Csv)
      data->setData("text/csv", m_text.toUtf8());
    if (!m_html.isEmpty()) data->setHtml(m_html);
    QApplication::clipboard()->setMimeData(data);
    copied->show();
  });
}
