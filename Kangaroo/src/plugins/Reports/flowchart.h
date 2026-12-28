#pragma once

#include <QPainterPath>
#include <QWidget>
#include <functional>
#include <vector>

namespace Reports {
// A parent's width is the sum of its outgoing flows. Leaf values must be
// positive.
struct Flow {
  QString label;
  double value;  // Proportional ribbon weight, after adjustments.
  std::vector<Flow> children;
  double actual;  // Unadjusted amount for labels and percentages.
  std::function<void()> activate;
};

class FlowChart : public QWidget {
 public:
  explicit FlowChart(QWidget* parent);
  void setFlows(std::vector<Flow> flows, int precision);
  QSize sizeHint() const override { return {850, 290}; }

 protected:
  void paintEvent(QPaintEvent*) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void leaveEvent(QEvent*) override;

 private:
  std::vector<Flow> m_flows;
  int m_precision = 2;
  struct Region {
    QPainterPath shape;
    QVector<const Flow*> path;
    const Flow* displayed;
  };
  const Region* regionAt(const QPoint& point) const;
  QVector<const Flow*> m_hover;
  QVector<Region> m_regions;
};
}  // namespace Reports
