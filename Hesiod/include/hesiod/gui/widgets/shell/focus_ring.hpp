/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QRect>
#include <QWidget>

#include "hesiod/gui/motion/motion.hpp"

namespace hesiod
{

// The outline that shows which control has the keyboard focus. One per
// window, a child of the window laid over the focused control by
// FocusNavigator. It paints only its own gray border, takes no input, and
// glides from control to control instead of jumping; with interface
// animations off it is simply moved.
class FocusRing final : public QWidget
{
  Q_OBJECT

public:
  explicit FocusRing(QWidget *window);

  // rect: in the window's coordinates, the gap around the control included
  void aim(const QRect &rect, qreal corner, bool with_glide);
  void dismiss();

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  void place();

  Anim  glide{1.0};
  Anim  fade;
  QRect from;
  QRect to;
  qreal from_radius = 0.0;
  qreal to_radius = 0.0;
  qreal radius = 0.0;
};

} // namespace hesiod
