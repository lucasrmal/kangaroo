#include "periodselector.h"

#include <QDate>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QScreen>
#include <QStyle>
#include <QToolButton>
#include <array>

#include "../core.h"

namespace KLib {
namespace {
constexpr int firstYear = 1001;
constexpr int lastYear = 9998;
constexpr int columns = 4;
constexpr int pageSize = 12;

class PeriodPopup : public QFrame {
 public:
  explicit PeriodPopup(PeriodSelector* selector)
      : QFrame(selector, Qt::Popup), m_selector(selector) {
    setFrameShape(QFrame::StyledPanel);
    setStyleSheet(
        "QToolButton { border: 1px solid transparent; border-radius: 4px;"
        " padding: 6px; background: transparent; color: palette(window-text); }"
        "QToolButton:hover { background: palette(alternate-base); }"
        "QToolButton:checked { background: palette(highlight); color: "
        "palette(highlighted-text); }"
        "QToolButton[current=true] { border-color: palette(highlight); }"
        "QToolButton:focus { border: 1px dashed palette(window-text); }"
        "QToolButton:checked:focus { border-color: palette(highlighted-text); }"
        "QToolButton:disabled { color: palette(mid); }");
    auto* grid = new QGridLayout(this);
    grid->setSpacing(4);
    auto makeButton = [this, grid](int row, int col, int span = 1) {
      auto* button = new QToolButton(this);
      button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
      button->setFocusPolicy(Qt::StrongFocus);
      button->installEventFilter(this);
      grid->addWidget(button, row, col, 1, span);
      return button;
    };
    m_back = makeButton(0, 0);
    m_back->setArrowType(Qt::LeftArrow);
    m_heading = makeButton(0, 1, 2);
    auto headingFont = font();
    headingFont.setWeight(QFont::DemiBold);
    m_heading->setFont(headingFont);
    m_forward = makeButton(0, 3);
    m_forward->setArrowType(Qt::RightArrow);
    connect(m_back, &QToolButton::clicked, this, [this] { page(-1); });
    connect(m_forward, &QToolButton::clicked, this, [this] { page(1); });
    connect(m_heading, &QToolButton::clicked, this, [this] {
      m_years = !m_years;
      populate();
    });
    for (int i = 0; i < pageSize; ++i) {
      auto* cell = makeButton(i / columns + 1, i % columns);
      m_cells[i] = cell;
      cell->setCheckable(true);
      cell->setMinimumWidth(fontMetrics().horizontalAdvance("0000") + 22);
      connect(cell, &QToolButton::clicked, this, [this, i] {
        if (m_years) {
          m_year = m_pageStart + i;
          m_years = false;
          populate();
        } else {
          choose(i + 1);
        }
      });
    }
    m_divider = new QFrame(this);
    m_divider->setFrameShape(QFrame::HLine);
    m_divider->setFrameShadow(QFrame::Sunken);
    grid->addWidget(m_divider, 4, 0, 1, columns);
    m_full = makeButton(5, 0, columns);
    m_full->setCheckable(true);
    connect(m_full, &QToolButton::clicked, this, [this] { choose(0); });
  }

  void openAt(QToolButton* anchor) {
    m_year = m_selector->year();
    m_years = false;
    populate();
    adjustSize();
    const auto origin = anchor->mapToGlobal(QPoint());
    auto* screen = QGuiApplication::screenAt(origin);
    const auto bounds = (screen ? screen : QGuiApplication::primaryScreen())
                            ->availableGeometry();
    const int x = origin.x() + (anchor->width() - width()) / 2;
    int y = origin.y() + anchor->height() + 3;
    if (y + height() > bounds.bottom()) {
      y = origin.y() - height() - 3;
    }
    move(
        qBound(bounds.left(), x, qMax(bounds.left(), bounds.right() - width())),
        qMax(bounds.top(), y));
    show();
  }

 private:
  void choose(int month) {
    hide();
    m_selector->setFocus(Qt::PopupFocusReason);
    m_selector->setPeriod(m_year, month);
  }

  void page(int direction) {
    if (m_years) {
      m_pageStart += direction * pageSize;
    } else {
      m_year += direction;
    }
    populate(true);
  }

  void populate(bool paging = false) {
    const auto today = QDate::currentDate();
    const auto locale = QLocale();
    if (!paging) {
      m_pageStart = m_year - m_year % pageSize;
    }
    const int end = m_pageStart + pageSize - 1;
    m_heading->setText(m_years ? QString("%1 – %2").arg(m_pageStart).arg(end)
                               : QString::number(m_year) + "  ▾");
    m_heading->setToolTip(m_years ? tr("Show months") : tr("Choose year"));
    m_back->setToolTip(m_years ? tr("Previous years") : tr("Previous year"));
    m_forward->setToolTip(m_years ? tr("Next years") : tr("Next year"));
    m_back->setEnabled((m_years ? m_pageStart : m_year) > firstYear);
    m_forward->setEnabled((m_years ? end : m_year) < lastYear);
    m_divider->setVisible(!m_years);
    m_full->setVisible(!m_years);
    m_full->setText(tr("Full year %1").arg(m_year));
    m_full->setChecked(!m_selector->month() && m_year == m_selector->year());
    for (int i = 0; i < pageSize; ++i) {
      auto* cell = m_cells[i];
      const int year = m_years ? m_pageStart + i : m_year;
      cell->setEnabled(year >= firstYear && year <= lastYear);
      cell->setText(
          m_years ? QString::number(year)
                  : locale.standaloneMonthName(i + 1, QLocale::ShortFormat));
      cell->setChecked(year == m_selector->year() &&
                       (m_years || i + 1 == m_selector->month()));
      cell->setProperty("current", year == today.year() &&
                                       (m_years || i + 1 == today.month()));
      cell->style()->unpolish(cell);
      cell->style()->polish(cell);
    }
    if (!paging) {
      const int index =
          m_years ? m_year - m_pageStart : m_selector->month() - 1;
      (index < 0 ? m_full : m_cells[index])->setFocus();
    }
  }

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() != QEvent::KeyPress) {
      return false;
    }
    auto* key = static_cast<QKeyEvent*>(event);
    auto* button = static_cast<QToolButton*>(watched);
    if (key->key() == Qt::Key_Escape) {
      hide();
      m_selector->setFocus(Qt::PopupFocusReason);
      return true;
    }
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
      button->click();
      return true;
    }
    if (key->key() == Qt::Key_PageUp || key->key() == Qt::Key_PageDown) {
      auto* arrow = key->key() == Qt::Key_PageUp ? m_back : m_forward;
      arrow->click();
      return true;
    }
    int i = 0;
    while (i < pageSize && m_cells[i] != button) {
      ++i;
    }
    if (i == pageSize && button != m_full) {
      return false;
    }
    switch (key->key()) {
      case Qt::Key_Left:
        --i;
        break;
      case Qt::Key_Right:
        ++i;
        break;
      case Qt::Key_Up:
        i -= columns;
        break;
      case Qt::Key_Down:
        i += columns;
        break;
      default:
        return false;
    }
    if (i >= pageSize && !m_years) {
      m_full->setFocus();
    } else if (i >= 0 && i < pageSize) {
      m_cells[i]->setFocus();
    }
    return true;
  }

  PeriodSelector* m_selector;
  QFrame* m_divider;
  QToolButton *m_back, *m_heading, *m_forward, *m_full;
  std::array<QToolButton*, pageSize> m_cells;
  int m_year, m_pageStart;
  bool m_years = false;
};
}  // namespace

PeriodSelector::PeriodSelector(QWidget* parent) : QWidget(parent) {
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(3);
  auto makeButton = [this, layout] {
    auto* button = new QToolButton(this);
    button->setAutoRaise(true);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    button->setIconSize(QSize(20, 20));
    button->setFocusPolicy(Qt::StrongFocus);
    button->installEventFilter(this);
    layout->addWidget(button);
    return button;
  };
  m_previous = makeButton();
  m_previous->setIcon(Core::icon("go-left"));
  m_period = makeButton();
  m_period->setAutoRaise(false);
  m_period->setToolTip(tr("Choose month or full year"));
  setFocusProxy(m_period);
  m_next = makeButton();
  m_next->setIcon(Core::icon("go-right"));
  m_today = makeButton();
  m_today->setIcon(Core::icon("view-calendar"));
  m_today->setText(tr("Today"));
  m_today->setIconSize(QSize(24, 24));
  m_today->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
  auto* popup = new PeriodPopup(this);
  connect(m_period, &QToolButton::clicked, this,
          [this, popup] { popup->openAt(m_period); });
  connect(m_previous, &QToolButton::clicked, this, [this] { step(-1); });
  connect(m_next, &QToolButton::clicked, this, [this] { step(1); });
  connect(m_today, &QToolButton::clicked, this, [this] {
    const auto today = QDate::currentDate();
    setPeriod(today.year(), m_month ? today.month() : 0);
  });
  const auto today = QDate::currentDate();
  m_year = today.year();
  m_month = today.month();
  updateButtons();
}

void PeriodSelector::setPeriod(int year, int month) {
  if (year < firstYear || year > lastYear || month < 0 || month > 12 ||
      (m_year == year && m_month == month)) {
    return;
  }
  m_year = year;
  m_month = month;
  updateButtons();
  emit periodChanged(year, month);
}

void PeriodSelector::setShortMonthName(bool useShortName) {
  m_shortName = useShortName;
  updateButtons();
}

void PeriodSelector::step(int direction) {
  if (!m_month) {
    setPeriod(m_year + direction, 0);
    return;
  }
  auto next = QDate(m_year, m_month, 1).addMonths(direction);
  setPeriod(next.year(), next.month());
}

void PeriodSelector::updateButtons() {
  const QLocale locale;
  const auto format = m_shortName ? QLocale::ShortFormat : QLocale::LongFormat;
  auto text = [this, locale, format](int month) {
    return month ? tr("%1 %2")
                       .arg(locale.standaloneMonthName(month, format))
                       .arg(m_year)
                 : tr("Year %1").arg(m_year);
  };
  m_period->setText(text(m_month) + "  ▾");
  int width = 0;
  for (int i = 0; i <= 12; ++i) {
    width = qMax(width, fontMetrics().horizontalAdvance(text(i) + "  ▾"));
  }
  m_period->setFixedWidth(width + 24);
  m_previous->setToolTip(m_month ? tr("Previous month") : tr("Previous year"));
  m_next->setToolTip(m_month ? tr("Next month") : tr("Next year"));
  m_previous->setEnabled(m_year > firstYear || m_month > 1);
  m_next->setEnabled(m_year < lastYear || (m_month && m_month < 12));
}

bool PeriodSelector::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() != QEvent::KeyPress) {
    return false;
  }
  auto* key = static_cast<QKeyEvent*>(event);
  if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
    static_cast<QToolButton*>(watched)->click();
    return true;
  }
  if (watched == m_period &&
      (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right)) {
    step(key->key() == Qt::Key_Left ? -1 : 1);
    return true;
  }
  return false;
}
}  // namespace KLib
