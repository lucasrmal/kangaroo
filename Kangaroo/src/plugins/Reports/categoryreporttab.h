#pragma once

#include "../TabInterface/report/reportselector.h"
#include "categoryreport.h"

class QAction;
namespace KLib {
class PeriodSelector;
}
class QLabel;
class QTreeWidget;
class QToolButton;
namespace Reports {
class FlowChart;
class CategoryReportTab : public ReportTab {
  Q_OBJECT
 public:
  explicit CategoryReportTab(Kind kind, QWidget* parent = nullptr);
  void refresh() override;

 private:
  void selectCategories();
  void updatePeriod();
  Kind m_kind;
  Period m_period;
  QLabel *m_title, *m_comparison, *m_warning;
  QToolButton* m_chartInfo;
  QTreeWidget* m_table;
  FlowChart* m_chart;
  KLib::PeriodSelector* m_selector;
  QAction *m_categories, *m_showZeros, *m_showTable, *m_rolling;
};
}  // namespace Reports
