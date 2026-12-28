#include "reportsplugin.h"

#include <KangarooLib/ui/actionmanager/actionmanager.h>
#include <KangarooLib/ui/core.h>

#include <QAction>

#include "../TabInterface/report/reportselector.h"
#include "categoryreporttab.h"

using namespace KLib;
using namespace Reports;

bool ReportsPlugin::initialize(QString&) {
  auto registerCategoryReport = [this](Kind kind, const QString& title,
                                       const QString& icon, const QString& id) {
    auto* action = new QAction(Core::icon(icon), title, this);
    ActionManager::instance()->registerAction(action, id);
    ReportSelector::registerReport(
        action, [kind] { return new CategoryReportTab(kind); });
  };
  registerCategoryReport(Kind::Spending, tr("Spending by Category"),
                         "expense-account", "Report.Spending");
  registerCategoryReport(Kind::Income, tr("Income by Category"),
                         "income-account", "Report.Income");
  return true;
}

QString ReportsPlugin::author() const { return Core::APP_AUTHOR; }
QString ReportsPlugin::copyright() const { return Core::APP_COPYRIGHT; }
QString ReportsPlugin::url() const { return Core::APP_WEBSITE; }
