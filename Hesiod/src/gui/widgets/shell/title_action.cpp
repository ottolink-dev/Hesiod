/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <utility>

#include <QEnterEvent>
#include <QFontMetrics>
#include <QPainter>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/shell/title_action.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

namespace
{

constexpr int kHeight = 28;
constexpr int kIcon = 17;
constexpr int kInset = 9;
constexpr int kGap = 7;
constexpr int kRadius = 8;

} // namespace

QPixmap tinted_icon(const std::string &name, int size, const QColor &color, qreal dpr)
{
  QPixmap  pixmap = HSD_ICON(name).pixmap(QSize(size, size), dpr);
  QPainter p(&pixmap);
  p.setCompositionMode(QPainter::CompositionMode_SourceIn);
  p.fillRect(pixmap.rect(), color);
  return pixmap;
}

QColor discord_tint()
{
  const bool dark = HSD_CTX.app_settings.colors.bg_deep.lightnessF() < 0.5;
  return dark ? QColor("#8b95f7") : QColor("#5865f2");
}

TitleAction::TitleAction(const std::string &icon, const QString &label, QWidget *parent)
    : QAbstractButton(parent), icon_name(icon)
{
  this->setText(label);
  this->setAccessibleName(label);
  this->setCursor(Qt::PointingHandCursor);
  this->setFocusPolicy(Qt::NoFocus); // like the caption buttons next to it
  this->setAttribute(Qt::WA_Hover);
  this->setFont(meta::qt::ui_font(13));
  this->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void TitleAction::set_tint(const QColor &new_tint)
{
  this->tint = new_tint;
  this->tint_provider = nullptr;
  this->update();
}

void TitleAction::set_tint_provider(std::function<QColor()> provider)
{
  this->tint_provider = std::move(provider);
  this->update();
}

void TitleAction::set_emphasized(bool new_state)
{
  this->emphasized = new_state;
  this->update();
}

void TitleAction::set_compact(bool new_state)
{
  new_state = new_state && !this->icon_name.empty();
  if (this->compact == new_state)
    return;
  this->compact = new_state;
  this->updateGeometry();
  this->update();
}

QSize TitleAction::sizeHint() const
{
  int width = 2 * kInset;
  if (!this->icon_name.empty())
    width += kIcon;
  if (!this->compact)
  {
    width += QFontMetrics(this->font()).horizontalAdvance(this->text());
    if (!this->icon_name.empty())
      width += kGap;
  }
  return QSize(width, kHeight);
}

void TitleAction::enterEvent(QEnterEvent *event)
{
  this->hover_t.to(1.0, motion::hover_in, motion::enter());
  QAbstractButton::enterEvent(event);
}

void TitleAction::leaveEvent(QEvent *event)
{
  this->hover_t.to(0.0, motion::hover_out, motion::enter());
  QAbstractButton::leaveEvent(event);
}

void TitleAction::paintEvent(QPaintEvent *)
{
  const auto  &colors = HSD_CTX.app_settings.colors;
  const QColor provided = this->tint_provider ? this->tint_provider() : this->tint;
  const QColor tone = provided.isValid() ? provided : colors.accent;
  const qreal  hover = std::clamp(this->hover_t.value(), 0.0, 1.0);
  const qreal  heat = this->emphasized ? 1.0 : hover;

  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::SmoothPixmapTransform);

  QColor plate = tone;
  plate.setAlphaF(this->emphasized ? 0.24 + 0.12 * hover : 0.18 * hover);
  if (this->isDown())
    plate.setAlphaF(plate.alphaF() + 0.08);
  p.setPen(Qt::NoPen);
  p.setBrush(plate);
  p.drawRoundedRect(QRectF(this->rect()), kRadius, kRadius);

  // at rest the same gray as the caption glyphs
  const QColor rest = mix_colors(colors.text_primary, colors.bg_deep, 0.30);
  const QColor lit = mix_colors(tone, colors.text_primary, 0.35);
  const QColor ink = mix_colors(rest, lit, heat);

  int x = kInset;
  if (!this->icon_name.empty())
  {
    p.drawPixmap(QPoint(x, (this->height() - kIcon) / 2),
                 tinted_icon(this->icon_name, kIcon, ink, this->devicePixelRatioF()));
    x += kIcon + kGap;
  }
  if (!this->compact)
  {
    p.setPen(ink);
    p.setFont(this->font());
    p.drawText(QRect(x, 0, this->width() - x, this->height()),
               Qt::AlignLeft | Qt::AlignVCenter,
               this->text());
  }
}

} // namespace hesiod
