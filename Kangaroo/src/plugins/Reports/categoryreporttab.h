#pragma once

#include "../TabInterface/report/reportselector.h"
#include "categoryreport.h"

class QAction;
class QComboBox;
class QSpinBox;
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
  void setPeriod(Period period);
  void stepPeriod(int step);
  Kind m_kind;
  Period m_period;
  QLabel *m_title, *m_comparison, *m_warning;
  QToolButton* m_chartInfo;
  QTreeWidget* m_table;
  FlowChart* m_chart;
  QComboBox* m_month;
  QSpinBox* m_year;
  QAction *m_categories, *m_showZeros, *m_showTable, *m_rolling;
};
}  // namespace Reports
