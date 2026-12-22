/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QAbstractButton>

#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/arrival.hpp"

namespace hesiod
{

// The way to the Discord server, at the foot of the start screen's rail. The one
// coloured thing there, so it is seen by everybody who opens Hesiod without
// standing in the way of the projects above it.
class CommunityCard final : public QAbstractButton
{
  Q_OBJECT

public:
  explicit CommunityCard(QWidget *parent = nullptr);

  Arrival arrival;

protected:
  void enterEvent(QEnterEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;
  void paintEvent(QPaintEvent *event) override;

private:
  Anim hover_t{this};
};

} // namespace hesiod
