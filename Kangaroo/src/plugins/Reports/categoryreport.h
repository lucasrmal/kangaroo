#pragma once

#include <KangarooLib/amount.h>

#include <QDate>
#include <QSet>
#include <array>
#include <optional>
#include <vector>

namespace Reports {
enum class Kind { Spending, Income };

struct Period {
  int year;
  int month;  // Zero selects the calendar year.
  bool rolling = false;
  QDate start() const { return QDate(year, month ? month : 1, 1); }
  QDate end() const { return start().addMonths(month ? 1 : 12).addDays(-1); }
};

struct Totals {
  KLib::Amount current;
  KLib::Amount previous12;
  std::array<KLib::Amount, 12>
      trend;  // Oldest first, ending in the selected period.
  Totals& operator+=(const Totals& other);
  KLib::Amount monthlyAverage() const;
  std::optional<double> change(Period period) const;
};

struct Category {
  int id;
  QString name;
  Totals totals;
  std::vector<Category> children;
};

// Snapshots contain no live account pointers. Refresh explicitly to reread the
// book.
struct CategoryReport {
  Totals total;
  std::vector<Category> categories;
  QSet<QString> missingRates;
  static CategoryReport generate(Kind kind, Period period,
                                 const QSet<int>& excluded);
  static std::vector<Category> categoryTree(Kind kind);
};
}  // namespace Reports
