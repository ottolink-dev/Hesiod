/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QKeyEvent>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>

#include "meta_qt/widgets/collapsible_section.hpp"

#include "hesiod/gui/widgets/shell/focus_navigator.hpp"
#include "hesiod/gui/widgets/shell/focus_ring.hpp"
#include "hesiod/gui/widgets/shell/shell_style.hpp"

namespace hesiod
{

namespace
{

FocusRing *ring_of(QWidget *window, bool create)
{
  if (!window)
    return nullptr;
  if (auto *found = window->findChild<FocusRing *>(QString(), Qt::FindDirectChildrenOnly))
    return found;
  return create ? new FocusRing(window) : nullptr;
}

bool is_arrow(int key)
{
  return key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up ||
         key == Qt::Key_Down;
}

// widgets that keep every arrow for themselves, used or not
bool owns_arrows(const QWidget *w)
{
  return w->inherits("QAbstractItemView") || w->inherits("QGraphicsView") ||
         w->inherits("QOpenGLWidget") || w->inherits("QTextEdit") ||
         w->inherits("QPlainTextEdit") || w->inherits("QMenu") || w->inherits("QMenuBar");
}

// widgets that show their own focus (a caret, a selection) or are too large
// for an outline to mean anything
bool wants_ring(const QWidget *w)
{
  if (w->isWindow() || owns_arrows(w))
    return false;
  return !(w->inherits("QLineEdit") || w->inherits("QAbstractSpinBox") ||
           w->inherits("QAbstractScrollArea"));
}

// a destination for the arrows
bool is_stop(const QWidget *w, const QWidget *window)
{
  if (!(w->focusPolicy() & Qt::TabFocus) || !w->isEnabled())
    return false;
  if (w->window() != window || !w->isVisibleTo(window))
    return false;
  if (w->focusProxy() || qobject_cast<const FocusRing *>(w))
    return false;
  if (w->inherits("QGraphicsView") || w->inherits("QOpenGLWidget") ||
      w->inherits("QMenuBar"))
    return false; // canvases are entered on purpose, not passed through
  if (w->inherits("QAbstractScrollArea") && !w->inherits("QAbstractItemView") &&
      !w->inherits("QTextEdit") && !w->inherits("QPlainTextEdit"))
    return false; // a bare scroll area holds stops; it is not one
  return true;
}

// Where a widget is, in its window's coordinates, or an empty rect if it
// cannot be reached. A widget clipped away by a parent (the body of a folded
// section) is out of reach; one that is merely scrolled out of a scroll area
// is not: it keeps the place it would have if the area were tall enough, which
// is what orders the rows of a long panel correctly.
QRect place_in_window(const QWidget *w, const QWidget *window)
{
  QRect          r = w->rect();
  const QWidget *cur = w;
  bool           scrolled = false;

  while (cur != window)
  {
    const QWidget *parent = cur->parentWidget();
    if (!parent)
      return {};

    r.translate(cur->pos());

    const auto *area = qobject_cast<const QAbstractScrollArea *>(parent->parentWidget());
    if (area && area->viewport() == parent)
      scrolled = true;
    else if (!scrolled)
    {
      r &= parent->rect();
      if (r.isEmpty())
        return {};
    }

    cur = parent;
  }
  return r;
}

// the gap between two ranges on one axis; 0 when they overlap
int gap(int a0, int a1, int b0, int b1)
{
  if (b0 > a1)
    return b0 - a1;
  if (a0 > b1)
    return a0 - b1;
  return 0;
}

QWidget *neighbor(QWidget *from, int key)
{
  QWidget    *window = from->window();
  const QRect a = place_in_window(from, window);
  if (a.isEmpty())
    return nullptr;

  QWidget *best = nullptr;
  double   best_score = 0.0;

  const auto widgets = window->findChildren<QWidget *>();
  for (QWidget *w : widgets)
  {
    if (w == from || !is_stop(w, window))
      continue;
    if (from->isAncestorOf(w) || w->isAncestorOf(from))
      continue;

    const QRect b = place_in_window(w, window);
    if (b.isEmpty())
      continue;

    // it has to begin beyond the middle of where we are, in that direction
    double along = 0.0;
    double across = 0.0;
    double drift = 0.0;
    switch (key)
    {
    case Qt::Key_Down:
      if (b.top() < a.center().y() || b.center().y() <= a.center().y())
        continue;
      along = std::max(0, b.top() - a.bottom());
      across = gap(a.left(), a.right(), b.left(), b.right());
      drift = std::abs(b.center().x() - a.center().x());
      break;
    case Qt::Key_Up:
      if (b.bottom() > a.center().y() || b.center().y() >= a.center().y())
        continue;
      along = std::max(0, a.top() - b.bottom());
      across = gap(a.left(), a.right(), b.left(), b.right());
      drift = std::abs(b.center().x() - a.center().x());
      break;
    case Qt::Key_Right:
      if (b.left() < a.center().x() || b.center().x() <= a.center().x())
        continue;
      along = std::max(0, b.left() - a.right());
      across = gap(a.top(), a.bottom(), b.top(), b.bottom());
      drift = std::abs(b.center().y() - a.center().y());
      break;
    default: // left
      if (b.right() > a.center().x() || b.center().x() >= a.center().x())
        continue;
      along = std::max(0, a.left() - b.right());
      across = gap(a.top(), a.bottom(), b.top(), b.bottom());
      drift = std::abs(b.center().y() - a.center().y());
      break;
    }

    // Only what lies ahead, give or take a little: an arrow walks a column or
    // a row, it does not leap sideways into the next panel when one ends.
    if (across > shell::focus_sideways || along > shell::focus_reach)
      continue;

    const double score = along + shell::focus_across_weight * across +
                         (across > 0.0 ? shell::focus_across_penalty : 0.0) +
                         shell::focus_drift_weight * drift;
    if (!best || score < best_score)
    {
      best = w;
      best_score = score;
    }
  }
  return best;
}

void reveal(QWidget *w)
{
  for (QWidget *p = w->parentWidget(); p; p = p->parentWidget())
    if (auto *area = qobject_cast<QScrollArea *>(p))
      area->ensureWidgetVisible(w,
                                shell::focus_reveal_margin,
                                shell::focus_reveal_margin);
}

// The header of a collapsible section: Left folds it, Right opens it. Returns
// true if the key belongs to a header, whether or not it had anything to do.
bool fold_section(QWidget *focus, int key)
{
  if (key != Qt::Key_Left && key != Qt::Key_Right)
    return false;
  auto *button = qobject_cast<QToolButton *>(focus);
  if (!button)
    return false;

  meta::qt::CollapsibleSection *section = nullptr;
  int                           depth = 0;
  for (QWidget *p = focus->parentWidget(); p && depth < shell::focus_section_depth;
       p = p->parentWidget(), ++depth)
    if ((section = qobject_cast<meta::qt::CollapsibleSection *>(p)))
      break;
  if (!section)
    return false;

  const bool want_open = key == Qt::Key_Right;
  if (section->is_expanded() != want_open)
    button->click();
  return true;
}

qreal corner_of(const QWidget *w)
{
  const QVariant given = w->property("hsdFocusRadius");
  if (given.isValid())
    return given.toReal();
  return std::min(shell::focus_ring_corner, w->height() / 2.0);
}

} // namespace

void FocusNavigator::install(QApplication &app)
{
  app.installEventFilter(new FocusNavigator(&app));
}

bool FocusNavigator::eventFilter(QObject *watched, QEvent *event)
{
  switch (event->type())
  {
  case QEvent::KeyPress:
    return this->key_press(watched, static_cast<QKeyEvent *>(event));

  case QEvent::MouseButtonPress:
    this->keyboard = false;
    this->hide_ring();
    break;

  case QEvent::FocusIn:
    if (auto *w = qobject_cast<QWidget *>(watched))
    {
      if (this->keyboard && wants_ring(w))
        this->show_ring(w, true);
      else
        this->hide_ring();
    }
    break;

  case QEvent::WindowDeactivate:
    if (this->ring_target && watched == this->ring_target->window())
      this->hide_ring();
    break;

  case QEvent::Move:
  case QEvent::Resize:
  case QEvent::Hide:
    // whatever carries the ringed control moved (a panel scrolled, a section
    // opened above it): follow it, once, after the layout has settled
    if (this->ring_target && !this->reseat_queued && watched != this->ring.data())
    {
      auto *w = qobject_cast<QWidget *>(watched);
      if (w && (w == this->ring_target || w->isAncestorOf(this->ring_target)))
      {
        this->reseat_queued = true;
        QTimer::singleShot(0,
                           this,
                           [this]()
                           {
                             this->reseat_queued = false;
                             this->reseat_ring();
                           });
      }
    }
    break;

  default:
    break;
  }
  return false;
}

bool FocusNavigator::key_press(QObject *watched, QKeyEvent *event)
{
  const int key = event->key();
  if (key == Qt::Key_Tab || key == Qt::Key_Backtab || is_arrow(key))
  {
    // The keyboard takes over from the mouse: say where the focus already is
    // before the key moves it.
    if (!this->keyboard)
      if (QWidget *held = QApplication::focusWidget(); held && wants_ring(held))
        this->show_ring(held, false);
    this->keyboard = true;
  }

  if (!is_arrow(key))
    return false;
  if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
    return false;
  if (QApplication::activePopupWidget())
    return false;

  auto    *w = qobject_cast<QWidget *>(watched);
  QWidget *focus = QApplication::focusWidget();
  if (!w || !focus || owns_arrows(focus))
    return false;

  bool ours = false;
  bool plain_button = false;
  if (w == focus)
  {
    // The key is on its way to the focused control. Nearly everything is left
    // to decide for itself; a plain button is not, because Qt would treat the
    // arrows on it as Tab and Shift+Tab, which is not where they point.
    auto *button = qobject_cast<QAbstractButton *>(focus);
    if (button && !focus->property("hsdArrowKeys").toBool() && !button->autoExclusive() &&
        !button->group())
    {
      if (fold_section(focus, key))
      {
        this->show_ring(focus, false);
        return true;
      }
      ours = plain_button = true;
    }
  }
  else if (w->isAncestorOf(focus))
  {
    // the key came back up unused: the focused control had no use for it
    ours = true;
  }

  if (!ours)
    return false;

  // Nothing ahead: the focus stays. A plain button is not given the key
  // either, or Qt would move the focus by tab order after all.
  QWidget *next = neighbor(focus, key);
  if (!next)
    return plain_button;

  reveal(next);
  next->setFocus(Qt::TabFocusReason);
  return true;
}

void FocusNavigator::show_ring(QWidget *target, bool glide)
{
  if (!target)
    return;
  QWidget *window = target->window();

  // the part of the control that is actually on screen
  const QRect visible = target->visibleRegion().boundingRect();
  if (visible.isEmpty())
  {
    this->hide_ring();
    return;
  }

  FocusRing *next = ring_of(window, true);
  if (this->ring && this->ring != next)
    this->ring->dismiss();

  const int   g = shell::focus_ring_gap;
  const QRect rect = QRect(target->mapTo(window, visible.topLeft()), visible.size())
                         .adjusted(-g, -g, g, g);

  this->ring = next;
  this->ring_target = target;
  next->aim(rect, corner_of(target), glide);
}

void FocusNavigator::hide_ring()
{
  if (this->ring)
    this->ring->dismiss();
  this->ring_target = nullptr;
}

void FocusNavigator::reseat_ring()
{
  if (!this->ring_target || !this->ring)
    return;
  if (!this->ring_target->isVisible() || !this->ring_target->hasFocus())
  {
    this->hide_ring();
    return;
  }
  this->show_ring(this->ring_target, false);
}

} // namespace hesiod
