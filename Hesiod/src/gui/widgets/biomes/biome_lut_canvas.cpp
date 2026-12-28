/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include "highmap/world/biome/biome_lut.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_canvas.hpp"
#include "hesiod/gui/widgets/shell/menu_chrome.hpp"

namespace hesiod
{

namespace
{

constexpr int LUT_PREVIEW_RES = 112;

QColor vec3_to_qcolor(const glm::vec3 &c, int alpha = 255)
{
  return QColor(static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f),
                alpha);
}

} // namespace

BiomeLutCanvas::BiomeLutCanvas(QWidget *parent) : QWidget(parent)
{
  this->setMinimumHeight(210);
  this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  this->setMouseTracking(true);
  this->setAcceptDrops(true);
  this->setFocusPolicy(Qt::ClickFocus);
}

QSize BiomeLutCanvas::sizeHint() const { return QSize(260, 240); }

void BiomeLutCanvas::set_lut_data(const BiomeLutData &new_data)
{
  this->data = new_data;

  if (this->selected_idx >= static_cast<int>(this->data.entries.size()))
    this->selected_idx = this->data.entries.empty()
                             ? -1
                             : static_cast<int>(this->data.entries.size()) - 1;

  this->rebuild_lut_image();
  this->update();
}

void BiomeLutCanvas::set_temperature(float temp)
{
  const float clamped = std::max(0.002f, temp);
  if (std::abs(clamped - this->temperature) < 1e-5f)
    return;

  this->temperature = clamped;
  this->rebuild_lut_image();
  this->update();
}

void BiomeLutCanvas::set_show_base_colors(bool show_base)
{
  if (this->show_base_colors == show_base)
    return;

  this->show_base_colors = show_base;
  this->rebuild_lut_image();
  this->update();
}

void BiomeLutCanvas::set_show_density_overlay(bool show)
{
  if (this->show_density_overlay == show)
    return;

  this->show_density_overlay = show;
  this->update();
}

void BiomeLutCanvas::set_density_grid(const std::vector<float> &grid, int resolution)
{
  this->density_grid = grid;
  this->density_res = resolution;
  this->rebuild_density_image();
  this->update();
}

void BiomeLutCanvas::set_selected_index(int index)
{
  const int clamped = (index >= 0 && index < static_cast<int>(this->data.entries.size()))
                          ? index
                          : -1;
  if (this->selected_idx == clamped)
    return;

  this->selected_idx = clamped;
  this->update();
  Q_EMIT this->selection_changed(this->selected_idx);
}

// --- Coordinate helpers

QRectF BiomeLutCanvas::plot_rect() const
{
  constexpr qreal margin_left = 24.0;
  constexpr qreal margin_right = 8.0;
  constexpr qreal margin_top = 8.0;
  constexpr qreal margin_bottom = 22.0;

  return QRectF(margin_left,
                margin_top,
                std::max(16.0, this->width() - margin_left - margin_right),
                std::max(16.0, this->height() - margin_top - margin_bottom));
}

QPointF BiomeLutCanvas::norm_to_widget(const glm::vec2 &norm) const
{
  const QRectF r = this->plot_rect();
  const qreal  px = r.left() + std::clamp(norm.x, 0.0f, 1.0f) * r.width();
  const qreal  py = r.bottom() - std::clamp(norm.y, 0.0f, 1.0f) * r.height();
  return QPointF(px, py);
}

glm::vec2 BiomeLutCanvas::widget_to_norm(const QPointF &pos) const
{
  const QRectF r = this->plot_rect();
  const float  nx = static_cast<float>((pos.x() - r.left()) / std::max(1.0, r.width()));
  const float ny = static_cast<float>((r.bottom() - pos.y()) / std::max(1.0, r.height()));
  return {std::clamp(nx, 0.0f, 1.0f), std::clamp(ny, 0.0f, 1.0f)};
}

int BiomeLutCanvas::hit_test_pin(const QPointF &pos, qreal radius) const
{
  int   best_idx = -1;
  qreal best_dist2 = radius * radius;

  for (int i = 0; i < static_cast<int>(this->data.entries.size()); ++i)
  {
    const QPointF p = this->norm_to_widget(this->data.entries[i].centroid);
    const qreal   dx = pos.x() - p.x();
    const qreal   dy = pos.y() - p.y();
    const qreal   d2 = dx * dx + dy * dy;

    if (d2 <= best_dist2)
    {
      best_dist2 = d2;
      best_idx = i;
    }
  }

  return best_idx;
}

// --- Offscreen image rendering

void BiomeLutCanvas::rebuild_lut_image()
{
  this->lut_image = QImage(LUT_PREVIEW_RES, LUT_PREVIEW_RES, QImage::Format_RGB888);

  if (this->data.entries.empty())
  {
    this->lut_image.fill(QColor(36, 36, 40));
    return;
  }

  const hmap::BiomeLUT lut = to_hmap_lut(this->data);
  const size_t         n = this->data.entries.size();

  std::vector<glm::vec3> colors;
  colors.reserve(n);

  for (const auto &entry : this->data.entries)
  {
    if (this->show_base_colors)
      colors.push_back(entry.biome.colors.base);
    else
      colors.push_back(get_entry_display_color(entry));
  }

  for (int py = 0; py < LUT_PREVIEW_RES; ++py)
  {
    const float y = 1.0f -
                    static_cast<float>(py) / static_cast<float>(LUT_PREVIEW_RES - 1);
    uchar *scan = this->lut_image.scanLine(py);

    for (int px = 0; px < LUT_PREVIEW_RES; ++px)
    {
      const float x = static_cast<float>(px) / static_cast<float>(LUT_PREVIEW_RES - 1);
      const std::vector<float> w = lut.weights(x, y, this->temperature);

      glm::vec3 col(0.0f);
      for (size_t k = 0; k < n && k < w.size(); ++k)
        col += w[k] * colors[k];

      scan[3 * px + 0] = static_cast<uchar>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f);
      scan[3 * px + 1] = static_cast<uchar>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f);
      scan[3 * px + 2] = static_cast<uchar>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f);
    }
  }
}

void BiomeLutCanvas::rebuild_density_image()
{
  if (this->density_res <= 0 || static_cast<int>(this->density_grid.size()) !=
                                    this->density_res * this->density_res)
  {
    this->density_image = QImage();
    return;
  }

  this->density_image = QImage(this->density_res,
                               this->density_res,
                               QImage::Format_RGBA8888);
  this->density_image.fill(Qt::transparent);

  for (int gy = 0; gy < this->density_res; ++gy)
  {
    const int py = this->density_res - 1 - gy;
    uchar    *scan = this->density_image.scanLine(py);

    for (int gx = 0; gx < this->density_res; ++gx)
    {
      const float v = std::clamp(this->density_grid[gy * this->density_res + gx],
                                 0.0f,
                                 1.0f);
      if (v <= 0.01f)
        continue;

      // subtle bright white-amber density mist showing where terrain pixels fall
      const float boost = std::pow(v, 0.55f);
      scan[4 * gx + 0] = 255;
      scan[4 * gx + 1] = 250;
      scan[4 * gx + 2] = 235;
      scan[4 * gx + 3] = static_cast<uchar>(std::clamp(boost * 145.0f, 0.0f, 165.0f));
    }
  }
}

// --- Painting

void BiomeLutCanvas::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const QRectF r = this->plot_rect();
  const auto  &palette = HSD_CTX.app_settings.colors;

  // --- Rounded clip for plot background

  QPainterPath clip_path;
  clip_path.addRoundedRect(r, 5.0, 5.0);

  p.save();
  p.setClipPath(clip_path);

  if (!this->lut_image.isNull())
    p.drawImage(r, this->lut_image);
  else
    p.fillRect(r, palette.bg_deep);

  // subtle grid lines at 0.25, 0.50, 0.75
  p.setPen(QPen(QColor(255, 255, 255, 36), 1.0, Qt::DashLine));
  for (float t : {0.25f, 0.50f, 0.75f})
  {
    const qreal gx = r.left() + t * r.width();
    const qreal gy = r.bottom() - t * r.height();
    p.drawLine(QPointF(gx, r.top()), QPointF(gx, r.bottom()));
    p.drawLine(QPointF(r.left(), gy), QPointF(r.right(), gy));
  }

  // live terrain (x, y) joint density overlay
  if (this->show_density_overlay && !this->density_image.isNull())
    p.drawImage(r, this->density_image);

  // drop preview crosshair
  if (this->drop_preview_norm.has_value())
  {
    const QPointF dp = this->norm_to_widget(*this->drop_preview_norm);
    p.setPen(QPen(palette.accent, 1.5, Qt::DashLine));
    p.drawLine(QPointF(dp.x(), r.top()), QPointF(dp.x(), r.bottom()));
    p.drawLine(QPointF(r.left(), dp.y()), QPointF(r.right(), dp.y()));
    p.setBrush(
        QColor(palette.accent.red(), palette.accent.green(), palette.accent.blue(), 70));
    p.drawEllipse(dp, 9.0, 9.0);
  }

  // --- Draw biome pins & labels

  QFont label_font = this->font();
  label_font.setPointSizeF(std::max(7.5, label_font.pointSizeF() - 1.5));
  p.setFont(label_font);
  const QFontMetricsF fm(label_font);

  for (int i = 0; i < static_cast<int>(this->data.entries.size()); ++i)
  {
    const auto   &entry = this->data.entries[i];
    const QPointF center = this->norm_to_widget(entry.centroid);
    const bool    is_selected = (i == this->selected_idx);
    const bool    is_hovered = (i == this->hovered_idx);

    // influence weight halo
    const qreal halo_r = std::clamp(8.0 + entry.weight * 12.0, 10.0, 44.0);
    QColor      halo_col = is_selected ? palette.accent : QColor(255, 255, 255, 110);
    halo_col.setAlpha(is_selected ? 175 : (is_hovered ? 120 : 55));
    p.setPen(QPen(halo_col, is_selected ? 1.5 : 1.0, Qt::DotLine));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(center, halo_r, halo_r);

    // pin dot
    const qreal  pin_r = is_selected ? 7.0 : (is_hovered ? 6.5 : 5.5);
    const QColor fill_col = vec3_to_qcolor(this->show_base_colors
                                               ? entry.biome.colors.base
                                               : get_entry_display_color(entry));

    p.setPen(QPen(QColor(15, 15, 18, 220), 2.2));
    p.setBrush(fill_col);
    p.drawEllipse(center, pin_r, pin_r);

    if (is_selected)
    {
      p.setPen(QPen(QColor(255, 255, 255, 240), 1.6));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(center, pin_r + 2.2, pin_r + 2.2);
    }

    // compact pill label
    const QString label = QString::fromStdString(entry.biome.label);
    const qreal   tw = fm.horizontalAdvance(label);
    const qreal   th = fm.height();
    const qreal   pad_x = 4.0;
    const qreal   pad_y = 1.5;

    qreal lx = center.x() - (tw * 0.5 + pad_x);
    qreal ly = center.y() - pin_r - th - pad_y * 2.0 - 3.0;

    if (ly < r.top() + 2.0)
      ly = center.y() + pin_r + 3.0;

    lx = std::clamp(lx, r.left() + 2.0, r.right() - (tw + pad_x * 2.0) - 2.0);
    ly = std::clamp(ly, r.top() + 2.0, r.bottom() - (th + pad_y * 2.0) - 2.0);

    const QRectF pill(lx, ly, tw + pad_x * 2.0, th + pad_y * 2.0);
    p.setPen(Qt::NoPen);
    p.setBrush(is_selected ? QColor(20, 22, 28, 220) : QColor(18, 18, 22, 170));
    p.drawRoundedRect(pill, 3.0, 3.0);

    p.setPen(is_selected ? QColor(255, 255, 255) : QColor(235, 235, 240, 230));
    p.drawText(pill, Qt::AlignCenter, label);
  }

  p.restore();

  // --- Plot border

  p.setPen(QPen(palette.border, 1.0));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(r, 5.0, 5.0);

  // --- Axis labels

  QFont axis_font = this->font();
  axis_font.setPointSizeF(std::max(7.5, axis_font.pointSizeF() - 1.0));
  p.setFont(axis_font);
  p.setPen(palette.text_secondary);

  const QString x_text = QString::fromStdString(this->data.x_label) + "  →";
  p.drawText(QRectF(r.left(), r.bottom() + 2.0, r.width(), 18.0),
             Qt::AlignCenter,
             x_text);

  p.save();
  p.translate(14.0, r.center().y());
  p.rotate(-90.0);
  const QString y_text = QString::fromStdString(this->data.y_label) + "  →";
  p.drawText(QRectF(-r.height() * 0.5, -12.0, r.height(), 18.0), Qt::AlignCenter, y_text);
  p.restore();
}

// --- Mouse & wheel interactions

void BiomeLutCanvas::mousePressEvent(QMouseEvent *event)
{
  if (event->button() != Qt::LeftButton)
  {
    QWidget::mousePressEvent(event);
    return;
  }

  const int idx = this->hit_test_pin(event->position());
  this->set_selected_index(idx);

  if (idx >= 0)
  {
    this->dragging_pin = true;
    this->setCursor(Qt::ClosedHandCursor);
    Q_EMIT this->edit_started();
    event->accept();
    return;
  }

  QWidget::mousePressEvent(event);
}

void BiomeLutCanvas::mouseMoveEvent(QMouseEvent *event)
{
  if (this->dragging_pin && this->selected_idx >= 0 &&
      this->selected_idx < static_cast<int>(this->data.entries.size()))
  {
    this->data.entries[this->selected_idx].centroid = this->widget_to_norm(
        event->position());
    this->rebuild_lut_image();
    this->update();
    Q_EMIT this->lut_preview_changed(this->data);
    event->accept();
    return;
  }

  const int idx = this->hit_test_pin(event->position());
  if (idx != this->hovered_idx)
  {
    this->hovered_idx = idx;
    this->setCursor(idx >= 0 ? Qt::OpenHandCursor : Qt::CrossCursor);
    this->update();
  }

  QWidget::mouseMoveEvent(event);
}

void BiomeLutCanvas::mouseReleaseEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && this->dragging_pin)
  {
    this->dragging_pin = false;
    this->setCursor(this->hovered_idx >= 0 ? Qt::OpenHandCursor : Qt::CrossCursor);
    Q_EMIT this->lut_committed(this->data);
    Q_EMIT this->edit_ended();
    event->accept();
    return;
  }

  QWidget::mouseReleaseEvent(event);
}

void BiomeLutCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
  {
    const int idx = this->hit_test_pin(event->position());
    if (idx < 0 && this->plot_rect().contains(event->position()))
    {
      Q_EMIT this->add_biome_requested(this->widget_to_norm(event->position()));
      event->accept();
      return;
    }
  }

  QWidget::mouseDoubleClickEvent(event);
}

void BiomeLutCanvas::wheelEvent(QWheelEvent *event)
{
  int target = this->hit_test_pin(event->position(), 18.0);
  if (target < 0)
    target = this->selected_idx;

  if (target < 0 || target >= static_cast<int>(this->data.entries.size()))
  {
    QWidget::wheelEvent(event);
    return;
  }

  const float delta = event->angleDelta().y() > 0 ? 0.1f : -0.1f;
  const float next_w = std::clamp(this->data.entries[target].weight + delta, 0.1f, 4.0f);

  if (std::abs(next_w - this->data.entries[target].weight) > 1e-4f)
  {
    this->set_selected_index(target);
    Q_EMIT this->edit_started();
    this->data.entries[target].weight = next_w;
    this->rebuild_lut_image();
    this->update();
    Q_EMIT this->lut_committed(this->data);
    Q_EMIT this->edit_ended();
  }

  event->accept();
}

void BiomeLutCanvas::contextMenuEvent(QContextMenuEvent *event)
{
  const int idx = this->hit_test_pin(event->pos());
  HsdMenu   menu("Biome LUT", this);

  if (idx >= 0)
  {
    this->set_selected_index(idx);

    QAction *dup_act = menu.addAction("Duplicate Biome Entry");
    QAction *reset_w = menu.addAction("Reset Weight (1.0)");
    menu.addSeparator();
    QAction *rm_act = menu.addAction("Remove from LUT");

    QAction *chosen = menu.exec(event->globalPos());
    if (chosen == dup_act)
    {
      Q_EMIT this->duplicate_entry_requested(idx);
    }
    else if (chosen == reset_w)
    {
      Q_EMIT this->edit_started();
      this->data.entries[idx].weight = 1.0f;
      this->rebuild_lut_image();
      this->update();
      Q_EMIT this->lut_committed(this->data);
      Q_EMIT this->edit_ended();
    }
    else if (chosen == rm_act)
    {
      Q_EMIT this->remove_entry_requested(idx);
    }
  }
  else if (this->plot_rect().contains(event->pos()))
  {
    QAction *add_act = menu.addAction("Add Biome Here...");
    if (menu.exec(event->globalPos()) == add_act)
      Q_EMIT this->add_biome_requested(this->widget_to_norm(event->pos()));
  }
}

// --- Drag and drop from BiomeLibraryWidget

void BiomeLutCanvas::dragEnterEvent(QDragEnterEvent *event)
{
  if (event->mimeData() && event->mimeData()->hasFormat(BIOME_MIME_TYPE))
  {
    event->acceptProposedAction();
    this->drop_preview_norm = this->widget_to_norm(event->position());
    this->update();
    return;
  }

  event->ignore();
}

void BiomeLutCanvas::dragMoveEvent(QDragMoveEvent *event)
{
  if (event->mimeData() && event->mimeData()->hasFormat(BIOME_MIME_TYPE))
  {
    event->acceptProposedAction();
    this->drop_preview_norm = this->widget_to_norm(event->position());
    this->update();
    return;
  }

  event->ignore();
}

void BiomeLutCanvas::dragLeaveEvent(QDragLeaveEvent *)
{
  this->drop_preview_norm.reset();
  this->update();
}

void BiomeLutCanvas::dropEvent(QDropEvent *event)
{
  this->drop_preview_norm.reset();

  if (event->mimeData() && event->mimeData()->hasFormat(BIOME_MIME_TYPE))
  {
    const std::string biome_id = QString::fromUtf8(
                                     event->mimeData()->data(BIOME_MIME_TYPE))
                                     .toStdString();
    const glm::vec2 pos = this->widget_to_norm(event->position());
    event->acceptProposedAction();
    this->update();

    if (!biome_id.empty())
      Q_EMIT this->biome_dropped(biome_id, pos);
    return;
  }

  this->update();
  event->ignore();
}

} // namespace hesiod
