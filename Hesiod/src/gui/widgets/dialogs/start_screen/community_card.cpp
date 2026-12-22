/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QEnterEvent>
#include <QKeyEvent>
#include <QPainter>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/community_card.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/start_screen_style.hpp"
#include "hesiod/gui/widgets/shell/title_action.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

namespace ss = start_screen;

CommunityCard::CommunityCard(QWidget *parent) : QAbstractButton(parent), arrival(this)
{
  this->setText(QStringLiteral("Join us on Discord"));
  this->setAccessibleName(this->text());
  this->setAccessibleDescription(QStringLiteral("Opens the invitation in the browser"));
  this->setCursor(Qt::PointingHandCursor);
  this->setFocusPolicy(Qt::StrongFocus);
  this->setProperty("hsdFocusRadius", ss::row_radius);
  this->setFixedHeight(ss::community_height);
  this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  this->setAttribute(Qt::WA_Hover);
}

void CommunityCard::enterEvent(QEnterEvent *event)
{
  this->hover_t.to(1.0, motion::hover_in, motion::enter());
  QAbstractButton::enterEvent(event);
}

void CommunityCard::leaveEvent(QEvent *event)
{
  this->hover_t.to(0.0, motion::hover_out, motion::enter());
  QAbstractButton::leaveEvent(event);
}

void CommunityCard::keyPressEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
  {
    this->click();
    return;
  }
  QAbstractButton::keyPressEvent(event);
}

void CommunityCard::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  if (!this->arrival.apply(p, ss::row_rise))
    return;

  const ControlTones t = control_tones();
  const QColor       tone = discord_tint();
  const qreal        hover = std::clamp(
      std::max(this->hover_t.value(), this->hasFocus() ? ss::focus_heat : 0.0),
      0.0,
      1.0);
  const QRectF box = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);

  p.setPen(QPen(mix_colors(t.content, tone, 0.34 + 0.22 * hover), 1.0));
  p.setBrush(mix_colors(t.content, tone, 0.13 + 0.07 * hover));
  p.drawRoundedRect(box, ss::row_radius, ss::row_radius);

  p.drawPixmap(
      QPointF(box.left() + ss::row_inset, box.center().y() - ss::community_icon / 2.0),
      tinted_icon("discord",
                  ss::community_icon,
                  mix_colors(tone, t.ink, 0.25 * hover),
                  this->devicePixelRatioF()));

  const QRectF text = box.adjusted(ss::row_inset + ss::community_icon + 12.0,
                                   10.0,
                                   -ss::row_inset,
                                   -10.0);
  p.setFont(meta::qt::ui_font(13, true));
  p.setPen(t.ink);
  p.drawText(text, Qt::AlignLeft | Qt::AlignTop, this->text());
  p.setFont(meta::qt::ui_font(12));
  p.setPen(t.ink_dim);
  p.drawText(text,
             Qt::AlignLeft | Qt::AlignBottom,
             QStringLiteral("Get help, share your terrains"));
}

} // namespace hesiod
