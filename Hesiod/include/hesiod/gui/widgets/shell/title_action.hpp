/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>

#include <QAbstractButton>
#include <QColor>
#include <QPixmap>

#include "hesiod/gui/motion/motion.hpp"

namespace hesiod
{

// A button in the title bar, left of the caption buttons: an icon, a word or
// both. Quiet like the rest of the bar until it is aimed at, then it takes its
// own tint. An emphasized one carries its tint all the time: for something that
// waits for an answer, such as an update.
class TitleAction final : public QAbstractButton
{
  Q_OBJECT

public:
  // `icon` is a name for HSD_ICON, or empty
  TitleAction(const std::string &icon, const QString &label, QWidget *parent = nullptr);

  void set_tint(const QColor &tint);
  void set_tint_provider(std::function<QColor()> provider);
  void set_emphasized(bool new_state);

  // only the icon, when the bar is short of room (no effect without an icon)
  void set_compact(bool new_state);

  QSize sizeHint() const override;

protected:
  void enterEvent(QEnterEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void paintEvent(QPaintEvent *event) override;

private:
  std::string             icon_name;
  QColor                  tint;
  std::function<QColor()> tint_provider;
  bool                    emphasized = false;
  bool                    compact = false;
  Anim                    hover_t{this};
};

// `name`'s icon in one colour
QPixmap tinted_icon(const std::string &name, int size, const QColor &color, qreal dpr);

// Discord's own blue, lightened on a dark theme where it would be too dim
QColor discord_tint();

} // namespace hesiod
