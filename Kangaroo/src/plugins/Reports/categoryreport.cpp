#include "categoryreport.h"

#include <KangarooLib/model/account.h>
#include <KangarooLib/model/currency.h>
#include <KangarooLib/model/ledger.h>
#include <KangarooLib/model/pricemanager.h>

#include <algorithm>
#include <cmath>

using namespace KLib;
namespace Reports {
Totals& Totals::operator+=(const Totals& other) {
  current += other.current;
  previous12 += other.previous12;
  for (size_t i = 0; i < trend.size(); ++i) {
    trend[i] += other.trend[i];
  }
  return *this;
}

Amount Totals::monthlyAverage() const {
  return previous12.toPrecision(Amount::MAX_PRECISION) / 12.0;
}

std::optional<double> Totals::change(Period period) const {
  if (previous12 <= 0) {
    return std::nullopt;
  }
  const double baseline = previous12.toDouble() / (period.month ? 12 : 1);
  return 100 * (current.toDouble() / baseline - 1);
}

namespace {
void collect(Account* parent, int type, std::vector<Category>& out,
             bool sortLevel = true) {
  for (auto* account : parent->getChildren()) {
    if (Account::generalType(account->type()) == type) {
      Category category{account->id(), account->name(), {}, {}};
      collect(account, type, category.children);
      out.push_back(std::move(category));
    } else {
      collect(account, type, out, false);
    }
  }
  if (!sortLevel) {
    return;
  }
  std::sort(out.begin(), out.end(), [](const Category& a, const Category& b) {
    return a.name.localeAwareCompare(b.name) < 0;
  });
}

struct Calculator {
  Period period;
  const QSet<int>& excluded;
  QSet<QString>& missingRates;
  Account* root = Account::getTopLevel();
  QString currency = root->mainCurrency();
  int precision = CurrencyManager::instance()->get(currency)->precision();

  Amount monthlyAmount(Account* account, QDate start) const {
    const auto end = start.addMonths(1).addDays(-1);
    const auto balances = account->ledger()->balancesBetween(start, end);
    Amount result;
    for (auto it = balances.begin(); it != balances.end(); ++it) {
      if (it.value() == 0) {
        continue;
      }
      if (it.key() == currency) {
        result += it.value();
        continue;
      }
      const double rate =
          PriceManager::instance()->rate(it.key(), currency, end);
      if (!std::isfinite(rate) || rate <= 0) {
        missingRates.insert(it.key());
        continue;
      }
      result += Amount(it.value().toDouble() * rate, precision);
    }
    return Account::negativeDebits(account->type()) ? -result : result;
  }

  Totals rollingTotals(Account* account) const {
    // Start with the prior, non-overlapping year. Slide the window one
    // month at a time so each month's ledger and rates are read only once.
    Totals totals;
    std::array<Amount, 12> months;
    const auto start = period.start().addMonths(-23);
    for (int i = 0; i < 12; ++i) {
      months[i] = monthlyAmount(account, start.addMonths(i));
      totals.previous12 += months[i];
    }
    totals.current = totals.previous12;
    for (int i = 0; i < 12; ++i) {
      totals.current -= months[i];
      totals.current += monthlyAmount(account, start.addMonths(i + 12));
      totals.trend[i] = totals.current;
    }
    return totals;
  }

  Totals populate(std::vector<Category>& categories) const {
    std::erase_if(categories, [this](const Category& c) {
      return excluded.contains(c.id);
    });
    Totals sum;
    for (auto& category : categories) {
      auto* account = root->account(category.id);
      Totals direct;
      if (account->ledger() && account->ledger()->count()) {
        if (period.rolling && period.month) {
          direct = rollingTotals(account);
        } else {
          // A month needs 13 buckets. A year needs two full calendar years.
          const int months = period.month ? 1 : 12;
          for (int offset = -12; offset < months; ++offset) {
            const auto amount =
                monthlyAmount(account, period.start().addMonths(offset));
            if (offset < 0) {
              direct.previous12 += amount;
            } else {
              direct.current += amount;
            }
            const int index = offset + 12 - months;
            if (index >= 0) {
              direct.trend[index] = amount;
            }
          }
        }
      }
      category.totals = populate(category.children);
      category.totals += direct;
      // A non-placeholder parent can have its own postings as well as children.
      if (!category.children.empty() &&
          (direct.previous12 != 0 || direct.current != 0 ||
           std::any_of(direct.trend.begin(), direct.trend.end(),
                       [](const Amount& a) { return a != 0; }))) {
        category.children.push_back(
            {Constants::NO_ID, QObject::tr("Direct entries"), direct, {}});
      }
      sum += category.totals;
    }
    std::stable_sort(categories.begin(), categories.end(),
                     [](const Category& a, const Category& b) {
                       return a.totals.current > b.totals.current;
                     });
    return sum;
  }
};
// Divide after summing so rounding individual categories cannot affect
// their parent's average. previous12 stays a sum for monthlyAverage().
void averageWindows(Totals& totals, std::vector<Category>& children) {
  for (auto& amount : totals.trend) {
    amount = amount.toPrecision(Amount::MAX_PRECISION) / 12.0;
  }
  totals.current = totals.trend.back();
  for (auto& child : children) {
    averageWindows(child.totals, child.children);
  }
}
}  // namespace

std::vector<Category> CategoryReport::categoryTree(Kind kind) {
  std::vector<Category> result;
  collect(Account::getTopLevel(),
          kind == Kind::Spending ? AccountType::EXPENSE : AccountType::INCOME,
          result);
  return result;
}

CategoryReport CategoryReport::generate(Kind kind, Period period,
                                        const QSet<int>& excluded) {
  CategoryReport report;
  report.categories = categoryTree(kind);
  report.total = Calculator{period, excluded, report.missingRates}.populate(
      report.categories);
  if (period.rolling && period.month) {
    averageWindows(report.total, report.categories);
  }
  return report;
}
}  // namespace Reports
