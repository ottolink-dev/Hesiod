/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QAbstractButton>

#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/model/nodes/post_effects.hpp"

namespace meta::qt
{
struct Theme;
} // namespace meta::qt

namespace hesiod
{

/** @brief The display at the head of a stage.
 *
 * Shows the effect's icon, the same one as on its tray toggle, and doubles as
 * its remove button: under the pointer the icon gives way to a cross. A
 * separate button for that would cost the slider next to it a fifth of its
 * rail.
 *
 * Drawn as a slider row's field is, in the same grays: its surface, its quiet
 * outline and its corners, the icon in the icon ink. A dark well with
 * an accent trace made a column of these the heaviest thing in the panel.
 */
class PostStageScope final : public QAbstractButton
{
  Q_OBJECT

public:
  PostStageScope(PostEffect effect, const meta::qt::Theme &theme, QWidget *parent);

protected:
  void enterEvent(QEnterEvent *event) override;

  void leaveEvent(QEvent *event) override;

  void focusInEvent(QFocusEvent *event) override;

  void focusOutEvent(QFocusEvent *event) override;

  void paintEvent(QPaintEvent *) override;

private:
  const PostEffect       effect;
  const meta::qt::Theme &theme;
  Anim                   armed_t{this}; ///< 0 showing the icon, 1 the cross
};

} // namespace hesiod
