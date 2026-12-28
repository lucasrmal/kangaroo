#pragma once

#include <QWidget>

class QToolButton;

namespace KLib {

// Month zero represents a full calendar year.
class PeriodSelector : public QWidget {
  Q_OBJECT
 public:
  explicit PeriodSelector(QWidget* parent = nullptr);
  int year() const { return m_year; }
  int month() const { return m_month; }
  void setPeriod(int year, int month);
  void setShortMonthName(bool useShortName);

 signals:
  void periodChanged(int year, int month);

 private:
  void step(int direction);
  void updateButtons();
  bool eventFilter(QObject* watched, QEvent* event) override;

  int m_year, m_month;
  bool m_shortName = false;
  QToolButton *m_previous, *m_period, *m_next, *m_today;
};
}  // namespace KLib
