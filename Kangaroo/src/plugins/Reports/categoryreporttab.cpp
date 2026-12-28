#include "categoryreporttab.h"

#include <KangarooLib/model/account.h>
#include <KangarooLib/model/currency.h>
#include <KangarooLib/ui/core.h>
#include <KangarooLib/ui/dialogs/camsegdialog.h>

#include <QAction>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

#include "../TabInterface/ledgertab.h"
#include "flowchart.h"

using namespace KLib;
namespace Reports {
namespace {
enum Column { Name, Actual, Average, Change, Trend };
QString money(const Amount& a) {
  auto* currency =
      CurrencyManager::instance()->get(Account::getTopLevel()->mainCurrency());
  return a.toPrecision(currency->precision()).toString();
}

QString percent(const Totals& totals, Period period) {
  const auto change = totals.change(period);
  if (!change) {
    return QStringLiteral("—");
  }
  return (*change > 0.05 ? "+" : "") + QLocale().toString(*change, 'f', 1) +
         "%";
}

struct ChartData {
  Kind kind;
  double threshold;
  std::function<void(int, bool)> selectRow;
  QStringList notes;

  // A negative child reduces the available width at this split. Pass the
  // adjusted width down the tree, keeping the original amounts for labels.
  std::vector<Flow> flows(const std::vector<Category>& categories,
                          const QString& parent, double width, int parentId,
                          int limit = 0) {
    Amount positive, deductions;
    QStringList negativeNames;
    for (const auto& category : categories) {
      const auto& amount = category.totals.current;
      if (amount < 0) {
        deductions -= amount;
        negativeNames << category.name;
      } else {
        positive += amount;
      }
    }
    if (positive == 0) {
      return {};
    }
    if (deductions > 0) {
      const auto description =
          kind == Kind::Spending
              ? QObject::tr("%1 in spending − %2 %3 refund = <b>%4 net</b>")
              : QObject::tr("%1 in income − %2 %3 adjustment = <b>%4 net</b>");
      notes << QString("<p><b>%1</b><br>%2</p>")
                   .arg(
                       parent.toHtmlEscaped(),
                       description.arg(money(positive), money(deductions),
                                       negativeNames.join(", ").toHtmlEscaped(),
                                       money(positive - deductions)));
    }
    const double scale = width / positive.toDouble();
    std::vector<Flow> result;
    double other = 0;
    for (const auto& c : categories) {
      const double amount = c.totals.current.toDouble();
      if (amount <= 0) {
        continue;
      }
      if (amount < threshold || (limit && int(result.size()) >= limit)) {
        other += amount;
        continue;
      }
      const bool direct = c.id == Constants::NO_ID;
      const int id = direct ? parentId : c.id;
      Flow f{
          c.name, amount * scale, {}, amount, [select = selectRow, id, direct] {
            select(id, direct);
          }};
      if (!c.children.empty()) {
        f.children = flows(c.children, c.name, f.value, c.id);
        if (f.children.size() == 1) {
          // A lone "Other" or "Direct entries" is less specific than its
          // parent. Only keep a single link for a real category.
          const auto child = std::find_if(
              c.children.begin(), c.children.end(),
              [](const Category& entry) { return entry.totals.current > 0; });
          if (child == c.children.end() || child->id == Constants::NO_ID ||
              child->totals.current.toDouble() < threshold) {
            f.children.clear();
          }
        }
      }
      result.push_back(std::move(f));
    }
    if (other > 0) {
      result.push_back(
          {QObject::tr("Other %1").arg(parent), other * scale, {}, other, {}});
    }
    return result;
  }
};

class TrendDelegate : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    QStyledItemDelegate::paint(painter, option, index);
    const auto values = index.data(Qt::UserRole).value<QVector<double>>();
    if (values.isEmpty()) {
      return;
    }
    auto [minimum, maximum] = std::minmax_element(values.begin(), values.end());
    const double low = qMin(0., *minimum), high = qMax(0., *maximum);
    painter->save();
    painter->setClipRect(option.rect);
    const QRectF area = option.rect.adjusted(10, 5, -12, -5);
    const double scale = high == low ? 0 : area.height() / (high - low);
    const double zero = area.bottom() + low * scale;
    const double step = area.width() / values.size();
    const bool selected = option.state & QStyle::State_Selected;
    painter->setPen(selected ? option.palette.highlightedText().color()
                             : QColor("#ced8e2"));
    painter->drawLine(QPointF(area.left(), zero), QPointF(area.right(), zero));
    for (int i = 0; i < values.size(); ++i) {
      const double dy = values[i] * scale;
      if (dy == 0) {
        continue;
      }
      const auto color = selected
                             ? option.palette.highlightedText().color()
                             : (i == values.size() - 1 ? QColor("#176ca3")
                                                       : QColor("#89b8d2"));
      painter->fillRect(QRectF(area.left() + i * step, qMin(zero, zero - dy),
                               qMax(1., step - 2), std::abs(dy)),
                        color);
    }
    painter->restore();
  }
};

constexpr int DirectRow = QTreeWidgetItem::UserType;

void addRows(QTreeWidgetItem* parent, const std::vector<Category>& categories,
             Period period, Kind kind) {
  for (const auto& category : categories) {
    const auto& totals = category.totals;
    const bool direct = category.id == Constants::NO_ID;
    auto* row = new QTreeWidgetItem(direct ? DirectRow : QTreeWidgetItem::Type);
    const auto name = direct ? QObject::tr("Other %1").arg(parent->text(Name))
                             : category.name;
    row->setText(Name, name);
    row->setData(
        Name, Qt::UserRole,
        direct ? parent->data(Name, Qt::UserRole) : QVariant(category.id));
    addRows(row, category.children, period, kind);
    if (row->childCount() == 1 && row->child(0)->type() == DirectRow) {
      delete row->takeChild(0);
    }
    // Keep the hierarchy when visible children cancel each other out.
    if (!row->childCount() && totals.current == 0 && totals.previous12 == 0) {
      delete row;
      continue;
    }
    parent->addChild(row);
    row->setText(Actual, money(totals.current));
    row->setData(Actual, Qt::UserRole, totals.current == 0);
    row->setText(Average, money(totals.monthlyAverage()));
    row->setText(Change, percent(totals, period));
    for (int column : {Actual, Average, Change}) {
      row->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }
    if (auto delta = totals.change(period); delta && std::abs(*delta) >= 0.05) {
      bool increase = *delta > 0;
      row->setForeground(
          Change,
          QColor(increase == (kind == Kind::Spending) ? "#b74332" : "#08745a"));
    }
    if (row->childCount()) {
      for (int column : {Name, Actual}) {
        auto font = row->font(column);
        font.setWeight(QFont::DemiBold);
        row->setFont(column, font);
      }
    }
    QVector<double> values;
    QStringList history;
    for (int i = 0; i < 12; ++i) {
      const auto& amount = totals.trend[i];
      values.append(amount.toDouble());
      history << QLocale().toString(period.end().addMonths(i - 11),
                                    "MMM yyyy") +
                     "    " + money(amount);
    }
    row->setData(Trend, Qt::UserRole, QVariant::fromValue(values));
    if (period.rolling) {
      history.prepend(QObject::tr("12-month averages ending in"));
    }
    row->setToolTip(Trend, history.join("\n"));
    row->setToolTip(Name, name);
    row->setSizeHint(Name, QSize(0, 29));
  }
}

// Filter the existing snapshot so the user's expanded branches stay intact.
bool filterZeroRows(QTreeWidgetItem* parent, bool showZeros) {
  bool hasVisibleChild = false;
  QTreeWidgetItem* direct = nullptr;
  for (int i = 0; i < parent->childCount(); ++i) {
    auto* row = parent->child(i);
    if (row->type() == DirectRow) {
      direct = row;
      continue;
    }
    const bool keepBranch = filterZeroRows(row, showZeros);
    const bool hide =
        !showZeros && !keepBranch && row->data(Actual, Qt::UserRole).toBool();
    row->setHidden(hide);
    hasVisibleChild |= !hide;
  }
  if (direct) {
    direct->setHidden(
        !hasVisibleChild ||
        (!showZeros && direct->data(Actual, Qt::UserRole).toBool()));
  }
  return hasVisibleChild;
}

QString exclusionKey(Kind kind) {
  return kind == Kind::Spending ? QStringLiteral("reports.spending.excluded")
                                : QStringLiteral("reports.income.excluded");
}

QSet<int> excludedCategories(Kind kind) {
  const auto key = exclusionKey(kind);
  const int type =
      kind == Kind::Spending ? AccountType::EXPENSE : AccountType::INCOME;
  QSet<int> excluded;
  for (auto* account : Account::getTopLevel()->accounts()) {
    if (Account::generalType(account->type()) == type &&
        account->properties()->get(key).toBool()) {
      excluded.insert(account->id());
    }
  }
  return excluded;
}

void categoryChoices(QTreeWidgetItem* parent,
                     const std::vector<Category>& categories,
                     const QSet<int>& excluded) {
  for (const auto& category : categories) {
    auto* item = new QTreeWidgetItem(parent);
    item->setData(0, Qt::UserRole, category.id);
    item->setText(0, category.name);
    item->setCheckState(
        0, excluded.contains(category.id) ? Qt::Checked : Qt::Unchecked);
    categoryChoices(item, category.children, excluded);
  }
}

void enableChildren(QTreeWidgetItem* item) {
  // Qt's invisible root is disabled, but it isn't an excluded category.
  const bool disabled =
      item != item->treeWidget()->invisibleRootItem() &&
      (item->isDisabled() || item->checkState(0) == Qt::Checked);
  for (int i = 0; i < item->childCount(); ++i) {
    auto* child = item->child(i);
    child->setDisabled(disabled);
    enableChildren(child);
  }
}
}  // namespace

CategoryReportTab::CategoryReportTab(Kind kind, QWidget* parent)
    : ReportTab(parent), m_kind(kind) {
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  auto* header = new QWidget(this);
  header->setStyleSheet("background: white; color: #20384a;");
  auto* head = new QGridLayout(header);
  head->setContentsMargins(16, 12, 16, 6);
  m_title = new QLabel(header);
  m_comparison = new QLabel(header);
  m_comparison->setStyleSheet("color: #536779");
  m_comparison->setWordWrap(true);
  m_warning = new QLabel(header);
  m_warning->setWordWrap(true);
  m_warning->setStyleSheet("color: #9c4c12");
  head->addWidget(m_title, 0, 0);
  head->addWidget(m_comparison, 1, 0);
  head->addWidget(m_warning, 2, 0);
  layout->addWidget(header);

  auto* splitter = new QSplitter(Qt::Vertical, this);
  splitter->setChildrenCollapsible(false);
  splitter->setHandleWidth(5);
  m_chart = new FlowChart(splitter);
  m_chart->setMinimumHeight(190);
  m_chartInfo = new QToolButton(m_chart);
  m_chartInfo->setAutoRaise(true);
  m_chartInfo->setIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));
  m_chartInfo->setAccessibleName(tr("About the chart"));
  auto* overlay = new QVBoxLayout(m_chart);
  overlay->setContentsMargins(6, 0, 0, 4);
  overlay->addWidget(m_chartInfo, 0, Qt::AlignLeft | Qt::AlignBottom);
  connect(m_chartInfo, &QToolButton::clicked, this, [this] {
    QToolTip::showText(m_chartInfo->mapToGlobal(m_chartInfo->rect().topRight()),
                       m_chartInfo->toolTip(), m_chartInfo);
  });
  m_table = new QTreeWidget(splitter);
  m_table->setMinimumHeight(110);
  m_table->setAlternatingRowColors(true);
  m_table->setUniformRowHeights(true);
  m_table->setIndentation(18);
  m_table->setFrameShape(QFrame::NoFrame);
  m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_table->setExpandsOnDoubleClick(false);
  connect(m_table, &QTreeWidget::itemActivated, this, [](QTreeWidgetItem* row) {
    const int id = row->data(Name, Qt::UserRole).toInt();
    auto* account = Account::getTopLevel()->account(id);
    if (account && account->ledger()) {
      LedgerTabManager::instance()->openLedger(account);
    } else if (row->childCount()) {
      row->setExpanded(!row->isExpanded());
    }
  });
  m_table->setHeaderLabels({tr("Category"), tr("Amount"), tr("12-month avg."),
                            tr("Change"), tr("12-month trend")});
  m_table->setItemDelegateForColumn(Trend, new TrendDelegate(m_table));
  m_table->header()->setStretchLastSection(false);
  m_table->header()->setSectionResizeMode(Name, QHeaderView::Stretch);
  for (int col : {Actual, Average, Change}) {
    m_table->headerItem()->setTextAlignment(col,
                                            Qt::AlignRight | Qt::AlignVCenter);
  }
  m_table->setColumnWidth(Actual, 135);
  m_table->setColumnWidth(Average, 155);
  m_table->setColumnWidth(Change, 105);
  m_table->setColumnWidth(Trend, 150);
  m_table->header()->setMinimumSectionSize(100);
  m_table->header()->setMinimumHeight(31);
  m_table->header()->setStyleSheet(
      "QHeaderView::section { padding: 5px 7px; background: #edf3f7; color: "
      "#344e62; border: none; border-bottom: 1px solid #cdd9e2; }");
  splitter->setSizes({310, 340});
  layout->addWidget(splitter, 1);

  auto* bar = new QToolBar(this);
  bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  bar->setIconSize(QSize(24, 24));
  m_rolling =
      bar->addAction(Core::icon("office-chart-line"), tr("12-month average"));
  m_rolling->setCheckable(true);
  m_rolling->setToolTip(
      tr("Show the monthly average for the 12 months ending "
         "in the selected month, compared with the prior 12 months."));
  connect(m_rolling, &QAction::toggled, this, [this] { setPeriod(m_period); });
  m_showZeros = bar->addAction(Core::icon("view-form-table"), tr("Show zeroes"));
  m_showZeros->setCheckable(true);
  m_showZeros->setToolTip(
      tr("Show categories with a zero total this period "
         "and activity in the comparison period."));
  connect(m_showZeros, &QAction::toggled, this, [this](bool showZeros) {
    filterZeroRows(m_table->invisibleRootItem(), showZeros);
  });
  auto* chart = bar->addAction(Core::icon("office-chart-area"), tr("Chart"));
  chart->setCheckable(true);
  chart->setChecked(true);
  connect(chart, &QAction::toggled, m_chart, &QWidget::setVisible);
  m_showTable = bar->addAction(Core::icon("office-table"), tr("Table"));
  auto* table = m_showTable;
  table->setCheckable(true);
  table->setChecked(true);
  connect(table, &QAction::toggled, m_table, &QWidget::setVisible);
  // Hiding the last visible view switches to the other one.
  connect(chart, &QAction::toggled, table, [table](bool visible) {
    if (!visible) {
      table->setChecked(true);
    }
  });
  connect(table, &QAction::toggled, chart, [chart](bool visible) {
    if (!visible) {
      chart->setChecked(true);
    }
  });
  connect(table, &QAction::toggled, m_showZeros, &QAction::setEnabled);

  auto addSpace = [bar] {
    auto* space = new QWidget(bar);
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(space);
  };
  addSpace();
  bar->addAction(Core::icon("go-left"), tr("Previous"), this,
                 [this] { stepPeriod(-1); });
  m_month = new QComboBox(bar);
  m_month->setAccessibleName(tr("Month or full year"));
  m_month->addItem(tr("Full year"));
  for (int i = 1; i <= 12; ++i) {
    m_month->addItem(QLocale().standaloneMonthName(i));
  }
  bar->addWidget(m_month);
  m_year = new QSpinBox(bar);
  m_year->setAccessibleName(tr("Year"));
  m_year->setRange(1001, 9998);
  m_year->setKeyboardTracking(false);
  bar->addWidget(m_year);
  bar->addAction(Core::icon("go-right"), tr("Next"), this,
                 [this] { stepPeriod(1); });
  bar->addAction(Core::icon("view-calendar"), tr("Current"), this, [this] {
    const auto now = QDate::currentDate();
    setPeriod({now.year(), m_period.month ? now.month() : 0});
  });
  addSpace();

  m_categories =
      bar->addAction(Core::icon("configure"), tr("Excluded"), this,
                     &CategoryReportTab::selectCategories);
  m_categories->setToolTip(tr("Exclude categories from this report"));
  auto* refreshAction =
      bar->addAction(Core::icon("view-refresh"), tr("Refresh"), this,
                     &CategoryReportTab::refresh);
  refreshAction->setShortcut(Qt::Key_F5);
  refreshAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  addAction(refreshAction);
  layout->addWidget(bar);
  auto periodChanged = [this] {
    setPeriod({m_year->value(), m_month->currentIndex()});
  };
  connect(m_month, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          periodChanged);
  connect(m_year, QOverload<int>::of(&QSpinBox::valueChanged), this,
          periodChanged);
  const auto today = QDate::currentDate();
  setPeriod({today.year(), today.month()});
}

void CategoryReportTab::setPeriod(Period period) {
  if (period.year < m_year->minimum() || period.year > m_year->maximum()) {
    return;
  }
  m_rolling->setEnabled(period.month != 0);
  if (!period.month) {
    QSignalBlocker block(m_rolling);
    m_rolling->setChecked(false);
  }
  period.rolling = m_rolling->isChecked();
  m_period = period;
  QSignalBlocker month(m_month), year(m_year);
  m_month->setCurrentIndex(period.month);
  m_year->setValue(period.year);
  refresh();
}

void CategoryReportTab::stepPeriod(int step) {
  auto next = m_period.start().addMonths(m_period.month ? step : step * 12);
  setPeriod({next.year(), m_period.month ? next.month() : 0});
}

void CategoryReportTab::selectCategories() {
  CAMSEGDialog dialog(CAMSEGDialog::DialogWithPicture,
                      CAMSEGDialog::OkCancelButtons, this);
  dialog.setBothTitles(tr("Exclude categories"));
  dialog.setPicture(Core::pixmap("configure"));
  auto* layout = new QVBoxLayout(dialog.centralWidget());
  auto* hint =
      new QLabel(tr("Check a category to exclude it and its children from the "
                    "chart, totals and comparisons."));
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto* tree = new QTreeWidget;
  tree->setHeaderHidden(true);
  auto* root = tree->invisibleRootItem();
  const auto excluded = excludedCategories(m_kind);
  categoryChoices(root, CategoryReport::categoryTree(m_kind), excluded);
  enableChildren(root);
  tree->expandAll();
  layout->addWidget(tree);
  connect(tree, &QTreeWidget::itemChanged, tree, [tree](QTreeWidgetItem* item) {
    QSignalBlocker block(tree);
    enableChildren(item);
  });
  auto* clear = new QPushButton(tr("Include all"));
  connect(clear, &QPushButton::clicked, tree, [tree] {
    QSignalBlocker block(tree);
    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
      (*it)->setCheckState(0, Qt::Unchecked);
    }
    enableChildren(tree->invisibleRootItem());
  });
  layout->addWidget(clear, 0, Qt::AlignLeft);
  dialog.resize(480, 540);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  const auto key = exclusionKey(m_kind);
  for (QTreeWidgetItemIterator it(tree); *it; ++it) {
    const int id = (*it)->data(0, Qt::UserRole).toInt();
    const bool checked = (*it)->checkState(0) == Qt::Checked;
    if (checked == excluded.contains(id)) {
      continue;
    }
    if (auto* account = Account::getTopLevel()->account(id)) {
      if (checked) {
        account->properties()->set(key, true);
      } else {
        account->properties()->remove(key);
      }
    }
  }
  refresh();
}

void CategoryReportTab::refresh() {
  const auto excluded = excludedCategories(m_kind);
  const auto report = CategoryReport::generate(m_kind, m_period, excluded);
  const auto title = m_kind == Kind::Spending ? tr("Spending") : tr("Income");
  const auto date = QLocale().toString(m_period.start(),
                                       m_period.month ? "MMMM yyyy" : "yyyy");
  const bool rolling = m_period.rolling;
  const auto range = [](QDate first) {
    return tr("%1 – %2").arg(
        QLocale().toString(first, "MMM yyyy"),
        QLocale().toString(first.addMonths(11), "MMM yyyy"));
  };
  const auto first = m_period.start().addMonths(rolling ? -11 : 0);
  setWindowTitle(title + " · " +
                 (rolling ? tr("Monthly avg. · %1").arg(range(first)) : date));
  const auto currency = Account::getTopLevel()->mainCurrency();
  m_title->setText(
      QString("<span style='font-size: 15pt; font-weight:600'>%1</span>"
              "&nbsp;&nbsp;&nbsp;&nbsp; <span style='font-size: 15pt; "
              "color:#176ca3; font-weight:600'>%2</span> &nbsp;%3")
          .arg(windowTitle().toHtmlEscaped(),
               money(report.total.current).toHtmlEscaped(),
               currency.toHtmlEscaped()));
  const auto baseline =
      m_period.month ? tr("monthly average, %1").arg(range(first.addYears(-1)))
                     : tr("total for %1").arg(m_period.year - 1);
  const auto reference =
      m_period.month ? report.total.monthlyAverage() : report.total.previous12;
  m_comparison->setText(
      report.total.change(m_period)
          ? tr("%1 compared with the %2 (%3)")
                .arg(percent(report.total, m_period), baseline,
                     money(reference))
          : tr("No positive comparison amount for the %1.").arg(baseline));
  m_table->headerItem()->setText(
      Actual, rolling
                  ? tr("12-mo. avg.")
                  : (m_period.month ? tr("Month total") : tr("Year total")));
  m_table->headerItem()->setText(
      Average, rolling ? tr("Prior 12-mo. avg.") : tr("12-month avg."));
  m_table->headerItem()->setToolTip(
      Actual, rolling ? tr("Monthly average, %1").arg(range(first)) : date);
  m_table->headerItem()->setToolTip(
      Trend, rolling ? tr("Each bar is the monthly average for the 12 months "
                          "ending in that month.")
                     : tr("Monthly amounts ending in the selected period. "
                          "Hover over a trend for amounts."));
  m_table->headerItem()->setToolTip(
      Average, tr("Monthly average for the 12 months before the selected "
                  "period, including months with zero activity."));
  m_table->headerItem()->setToolTip(
      Change, tr("Change against the %1. A dash means the comparison amount "
                 "was zero or negative.")
                  .arg(baseline));
  m_categories->setText(excluded.isEmpty()
                            ? tr("Excluded")
                            : tr("Excluded (%1)").arg(excluded.size()));

  // Skip only the report's outer wrapper, keeping nested category names.
  auto* groups = &report.categories;
  QString rootLabel = title;
  int rootId = Constants::NO_ID;
  if (groups->size() == 1 && groups->front().children.size() > 1) {
    rootLabel = groups->front().name;
    rootId = groups->front().id;
    groups = &groups->front().children;
  }
  const double net = report.total.current.toDouble();
  double chartTotal = net;
  if (net <= 0) {
    // A nonpositive total cannot be the denominator of a flow diagram.
    chartTotal = 0;
    for (const auto& group : *groups) {
      chartTotal += qMax(0., group.totals.current.toDouble());
    }
  }
  auto selectRow = [this](int id, bool direct) {
    // Account names can repeat across branches. Resolve the snapshot by ID.
    for (QTreeWidgetItemIterator it(m_table); *it; ++it) {
      auto* row = *it;
      if (row->data(Name, Qt::UserRole).toInt() != id ||
          (row->type() == DirectRow) != direct) {
        continue;
      }
      m_showTable->setChecked(true);
      for (auto* parent = row->parent(); parent; parent = parent->parent()) {
        parent->setExpanded(true);
      }
      m_table->setCurrentItem(
          row, Name,
          QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
      m_table->scrollToItem(row, QAbstractItemView::PositionAtCenter);
      m_table->setFocus(Qt::MouseFocusReason);
      return;
    }
  };
  ChartData chart{m_kind, chartTotal * .03, selectRow, {}};
  m_chart->setFlows(chart.flows(*groups, rootLabel, chartTotal, rootId, 6),
                    CurrencyManager::instance()->get(currency)->precision());
  QString help;
  if (!chart.notes.isEmpty()) {
    help = tr("<b>Adjustments · %1</b>").arg(currency.toHtmlEscaped()) +
           chart.notes.join("") + "<hr>";
  }
  help +=
      tr("<b>Reading the chart</b>"
         "<p>Ribbon widths show each category’s share of the period total. "
         "Refunds reduce widths proportionally. Labels show actual amounts.</p>"
         "<p><b>Other</b> includes categories below 3% of the total and "
         "those beyond the six largest main categories.</p>"
         "<p>Click a category to select it in the table.</p>"
         "<p>Larger branches expand first. Drag the divider down to "
         "show more detail.</p>");
  m_chartInfo->setToolTip("<qt>" + help + "</qt>");
  QStringList warnings;
  if (!report.missingRates.isEmpty()) {
    warnings << tr("Missing exchange rates for %1. Totals omit those amounts.")
                    .arg(report.missingRates.values().join(", "));
  }
  if (net <= 0 && chartTotal > 0) {
    warnings << tr(
        "Chart shares use positive categories. The table and total include "
        "negative amounts.");
  }
  m_warning->setText(warnings.join(" "));
  m_warning->setVisible(!warnings.isEmpty());
  m_table->setUpdatesEnabled(false);
  m_table->clear();
  addRows(m_table->invisibleRootItem(), report.categories, m_period, m_kind);
  m_table->expandAll();
  if (!m_showZeros->isChecked()) {
    filterZeroRows(m_table->invisibleRootItem(), false);
  }
  m_table->setUpdatesEnabled(true);
}
}  // namespace Reports
