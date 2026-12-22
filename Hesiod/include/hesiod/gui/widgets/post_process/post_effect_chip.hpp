/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>

#include <QAbstractButton>

#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/model/nodes/post_effects.hpp"

namespace meta::qt
{
struct Theme;
} // namespace meta::qt

namespace hesiod
{

/** @brief One effect on the tray: lit when it is in the chain, a click moves it in
 * or out.
 *
 * Drawn as a tool on a toolbar is: a gray glyph, a soft plate under the pointer
 * and a deeper one while the effect is in the chain. The hover itself is the
 * tray's (see PostEffectTray), so moving along the row leaves a short trail.
 */
class PostEffectChip final : public QAbstractButton
{
  Q_OBJECT

public:
  PostEffectChip(PostEffect effect, const meta::qt::Theme &theme, QWidget *parent);

  const PostEffect          effect;
  std::function<void(bool)> on_hover;
  std::function<double()>   heat; ///< 0 cold .. 1 under the pointer, from the tray

protected:
  void enterEvent(QEnterEvent *event) override;

  void leaveEvent(QEvent *event) override;

  void mousePressEvent(QMouseEvent *event) override;

  void mouseReleaseEvent(QMouseEvent *event) override;

  void paintEvent(QPaintEvent *) override;

private:
  const meta::qt::Theme &theme;
  Anim                   lit_t{this};   ///< 0 off, 1 in the chain
  Anim                   press_t{this}; ///< 0 released, 1 held
  bool                   lit_target = false;
  bool                   seated = false;
};

} // namespace hesiod
