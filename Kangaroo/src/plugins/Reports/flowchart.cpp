#include "flowchart.h"

#include <QLayout>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <numeric>
#include <queue>

namespace Reports {
namespace {
QPainterPath ribbon(qreal x, qreal y, qreal endX, qreal endY, qreal height,
                    qreal right) {
  const qreal mid = (x + endX) / 2;
  QPainterPath path;
  path.moveTo(x, y);
  path.cubicTo(mid, y, mid, endY, endX, endY);
  path.lineTo(right, endY);
  path.lineTo(right, endY + height);
  path.lineTo(endX, endY + height);
  path.cubicTo(mid, endY + height, mid, y + height, x, y + height);
  path.closeSubpath();
  return path;
}

const QColor colors[] = {"#3273ba", "#098579", "#845abb", "#d38622",
                         "#ca586c", "#43879d", "#788697"};
// Alternate darker and lighter siblings. Blend back toward the main
// category at each split so deep branches stay in the same color family.
QColor branchColor(const QColor& base, const QColor& parent, size_t index) {
  if (index == 0) {
    return parent;
  }
  static constexpr int hueOffsets[] = {7, -8, -5, 10, 2, -11};
  static constexpr int lightOffsets[] = {-18, 24, -8, 30, 8, -24};
  const auto slot = index % std::size(hueOffsets);
  const int hue = (base.hslHue() + hueOffsets[slot] + 360) % 360;
  const int light = (base.lightness() + parent.lightness()) / 2;
  return QColor::fromHsl(hue, base.hslSaturation(),
                         qBound(40, light + lightOffsets[slot], 190));
}
}  // namespace

FlowChart::FlowChart(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setAccessibleName(tr("Category flow chart"));
}

void FlowChart::setFlows(std::vector<Flow> flows, int precision) {
  m_flows = std::move(flows);
  m_precision = precision;
  unsetCursor();
  m_hover.clear();
  m_regions.clear();
  update();
}

void FlowChart::resizeEvent(QResizeEvent* event) {
  unsetCursor();
  m_hover.clear();
  m_regions.clear();
  QWidget::resizeEvent(event);
}

void FlowChart::leaveEvent(QEvent*) {
  unsetCursor();
  m_hover.clear();
  update();
}

const FlowChart::Region* FlowChart::regionAt(const QPoint& point) const {
  for (const auto& region : m_regions) {
    if (region.shape.contains(point)) {
      return &region;
    }
  }
  return nullptr;
}

void FlowChart::mouseReleaseEvent(QMouseEvent* event) {
  const auto* region = regionAt(event->pos());
  if (event->button() == Qt::LeftButton && region &&
      region->displayed->activate) {
    // Showing the table can resize the chart and invalidate the hit regions.
    const auto activate = region->displayed->activate;
    activate();
    return;
  }
  QWidget::mouseReleaseEvent(event);
}

void FlowChart::mouseMoveEvent(QMouseEvent* event) {
  const auto* region = regionAt(event->pos());
  const auto hit = region ? region->path : QVector<const Flow*>{};
  if (region && region->displayed->activate) {
    setCursor(Qt::PointingHandCursor);
  } else {
    unsetCursor();
  }
  if (hit != m_hover) {
    m_hover = hit;
    update();
  }
}

void FlowChart::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.fillRect(rect(), Qt::white);
  m_regions.clear();
  const QColor ink("#213645");
  if (m_flows.empty()) {
    p.setPen(QColor("#577084"));
    p.drawText(rect(), Qt::AlignCenter,
               tr("No positive amounts for this period"));
    return;
  }
  const double total =
      std::accumulate(m_flows.begin(), m_flows.end(), 0.0,
                      [](double sum, const Flow& f) { return sum + f.value; });
  QFont regular = font();
  if (regular.pointSizeF() > 0) {
    regular.setPointSizeF(regular.pointSizeF() * 0.88);
  }
  p.setFont(regular);
  const int line = p.fontMetrics().height() + 1;
  const int h = height() - 24;
  const int groups = int(m_flows.size());
  const int bar = 7, start = 15;
  const int end = qMax(start + bar, width() - qBound(245, width() / 3, 330));
  const int maxDepth = qMax(1, (end - start) / qMax(175, 9 * line));
  const int gap = qBound(2, (h - groups * line) / qMax(1, groups - 1), 7);
  const int capacity = (h - gap * (groups - 1)) / line;

  // Spend the available label rows on the largest visible branches first.
  struct Branch {
    const Flow* flow;
    int level;
    bool operator<(const Branch& other) const {
      return flow->value < other.flow->value;
    }
  };
  std::priority_queue<Branch> candidates;
  for (const auto& group : m_flows) {
    candidates.push({&group, 1});
  }
  QSet<const Flow*> expanded;
  int leaves = groups, depth = 1;
  while (!candidates.empty()) {
    auto [flow, level] = candidates.top();
    candidates.pop();
    const int extra = int(flow->children.size()) - 1;
    if (level >= maxDepth || extra < 0 ||
        (extra > 0 && leaves + extra > capacity)) {
      continue;
    }
    expanded.insert(flow);
    leaves += extra;
    depth = qMax(depth, level + 1);
    for (const auto& child : flow->children) {
      candidates.push({&child, level + 1});
    }
  }

  const double step = double(end - start) / depth;
  const double minLine =
      qMin(double(line), (h - gap * (groups - 1)) / double(leaves));
  // Use spare height for sibling gaps without dropping detail in short charts.
  const double spare = h - gap * (groups - 1) - leaves * minLine;
  const double leafGap = qBound(0., spare / (2 * qMax(1, leaves - groups)), 4.);
  auto blockHeight = [&](auto&& self, const Flow& flow,
                         double scale) -> double {
    if (!expanded.contains(&flow)) {
      return qMax(minLine, flow.value * scale);
    }
    double height = leafGap * (flow.children.size() - 1);
    for (const auto& child : flow.children) {
      height += self(self, child, scale);
    }
    return height;
  };
  // Find a common scale for every ribbon while reserving room for small labels.
  // Leave room under the source for the corner button, even for one ribbon.
  // The leaves can still use the full height on the right.
  const int sourceBottom = layout()
                               ? height() - layout()->minimumSize().height() - 6
                               : height() - 12;
  double lo = 0, hi = qMin(h, sourceBottom - 12) / total;
  for (int i = 0; i < 24; ++i) {
    double scale = (lo + hi) / 2, used = gap * (groups - 1);
    for (const auto& f : m_flows) {
      used += blockHeight(blockHeight, f, scale);
    }
    if (used <= h) {
      lo = scale;
    } else {
      hi = scale;
    }
  }
  QFont bold = regular;
  bold.setWeight(QFont::DemiBold);
  const auto money = [this](double amount) {
    return QLocale().toString(amount, 'f', m_precision);
  };
  auto label = [&](int x, int right, double y, const QString& name,
                   const QString& value, bool strong) {
    p.setFont(strong ? bold : regular);
    const int space = right - x;
    const int numberWidth = qMin(name.isEmpty() ? space : space * 2 / 3,
                                 p.fontMetrics().horizontalAdvance(value) + 2);
    p.setPen(ink);
    p.drawText(QRectF(x, y - line / 2., space - numberWidth - 7, line),
               Qt::AlignLeft | Qt::AlignVCenter,
               p.fontMetrics().elidedText(name, Qt::ElideRight,
                                          qMax(0, space - numberWidth - 7)));
    p.drawText(QRectF(right - numberWidth, y - line / 2., numberWidth, line),
               Qt::AlignRight | Qt::AlignVCenter,
               p.fontMetrics().elidedText(value, Qt::ElideRight, numberWidth));
  };

  double origin = qMin((height() - total * lo) / 2, sourceBottom - total * lo);
  double top = 12;
  for (int i = 0; i < groups; ++i) {
    const Flow& f = m_flows[i];
    const double thickness = f.value * lo;
    const auto color = colors[i % std::size(colors)];
    QVector<const Flow*> branch;

    // Each node is both the end of its incoming ribbon and the source of
    // its children. Keep short branches level up to the common label column.
    auto draw = [&](auto&& self, const Flow& node, int level, double source,
                    double y, const QColor& shade) -> double {
      branch.append(&node);
      // Ancestors and descendants share the same path up to the shorter depth.
      const int shared = qMin(branch.size(), m_hover.size());
      const bool active = shared && branch[shared - 1] == m_hover[shared - 1];
      p.setOpacity(m_hover.isEmpty() || active ? 1.0 : .40);
      QPainterPath region;
      region.setFillRule(Qt::WindingFill);
      if (level == 1) {
        const QRectF originBar(start, origin, bar, thickness);
        p.fillRect(originBar, color);
        region.addRect(originBar);
      }
      const double block = blockHeight(blockHeight, node, lo);
      const double center = y + block / 2;
      const double size = node.value * lo;
      const double nodeY = center - size / 2;
      const double x = start + level * step;
      const bool split = expanded.contains(&node);
      const auto path =
          ribbon(x - step + bar, source, x, nodeY, size, split ? x : end);
      auto fill = shade;
      fill.setAlpha(active ? 160 : 98);
      p.fillPath(path, fill);
      // Keep even the smallest flows visible between the separators.
      p.strokePath(path,
                   QPen(QColor(255, 255, 255, 210), qMin(1.5, size * .35)));
      region.addPath(path);
      const QRectF marker(split ? x : end, nodeY, bar, size);
      p.fillRect(marker, shade);
      region.addRect(marker);
      // When the next level won't fit, follow unbranched paths to the
      // most specific category without spending another column.
      const Flow* displayed = &node;
      while (!split && displayed->children.size() == 1) {
        displayed = &displayed->children.front();
      }
      const auto share =
          QLocale().toString(100 * displayed->actual / total, 'f', 1) + "%";
      if (!split) {
        label(end + bar + 8, width() - 16, center, displayed->label,
              money(displayed->actual) + "   " + share, level == 1);
        region.addRect(QRectF(end, y, width() - end, block));
      } else {
        p.setFont(bold);
        const auto metrics = p.fontMetrics();
        const QString suffix = "  " + share;
        const auto name = metrics.elidedText(
            node.label, Qt::ElideRight,
            int(step) - bar - 26 - metrics.horizontalAdvance(suffix));
        const auto text = name + suffix;
        const int w = metrics.horizontalAdvance(text) + 12;
        const QRectF tag(x - w - 4, center - line / 2., w, line);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 205));
        p.drawRoundedRect(tag, 4, 4);
        p.setPen(ink);
        p.drawText(tag, Qt::AlignCenter, text);
        region.addRect(tag);
      }
      m_regions.append(Region{region, branch, displayed});
      if (split) {
        double childY = y, offset = nodeY;
        size_t index = 0;
        for (const auto& child : node.children) {
          const auto next = branchColor(color, shade, index++);
          childY +=
              self(self, child, level + 1, offset, childY, next) + leafGap;
          offset += child.value * lo;
        }
      }
      branch.removeLast();
      return block;
    };
    top += draw(draw, f, 1, origin, top, color) + gap;
    origin += thickness;
  }
}
}  // namespace Reports
