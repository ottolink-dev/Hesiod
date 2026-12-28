/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <optional>
#include <string>
#include <vector>

#include <QImage>
#include <QWidget>

#include <glm/vec2.hpp>

#include "hesiod/model/biomes/biome_serialization.hpp"

namespace hesiod
{

inline constexpr char BIOME_MIME_TYPE[] = "application/x-hesiod-biome-id";

/**
 * @class BiomeLutCanvas
 * @brief Interactive 2D Whittaker-style BiomeLUT canvas supporting live softmax
 * preview, terrain input density overlay, pin dragging, wheel weight tuning,
 * and biome drag-and-drop from the global BiomeLibraryWidget.
 */
class BiomeLutCanvas : public QWidget
{
  Q_OBJECT

public:
  explicit BiomeLutCanvas(QWidget *parent = nullptr);

  void set_lut_data(const BiomeLutData &data);
  void set_temperature(float temp);
  void set_show_base_colors(bool show_base);
  void set_show_density_overlay(bool show);
  void set_density_grid(const std::vector<float> &grid, int resolution);
  void set_selected_index(int index);

  int                 selected_index() const { return this->selected_idx; }
  const BiomeLutData &lut_data() const { return this->data; }
  QSize               sizeHint() const override;

signals:
  void selection_changed(int index);
  void edit_started();
  void lut_preview_changed(const BiomeLutData &data);
  void lut_committed(const BiomeLutData &data);
  void edit_ended();
  void add_biome_requested(const glm::vec2 &pos);
  void biome_dropped(const std::string &biome_id, const glm::vec2 &pos);
  void remove_entry_requested(int index);
  void duplicate_entry_requested(int index);

protected:
  void paintEvent(QPaintEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;
  void contextMenuEvent(QContextMenuEvent *event) override;
  void dragEnterEvent(QDragEnterEvent *event) override;
  void dragMoveEvent(QDragMoveEvent *event) override;
  void dragLeaveEvent(QDragLeaveEvent *event) override;
  void dropEvent(QDropEvent *event) override;

private:
  QRectF    plot_rect() const;
  QPointF   norm_to_widget(const glm::vec2 &norm) const;
  glm::vec2 widget_to_norm(const QPointF &pos) const;
  int       hit_test_pin(const QPointF &pos, qreal radius = 11.0) const;

  void rebuild_lut_image();
  void rebuild_density_image();

  BiomeLutData       data;
  float              temperature = 0.08f;
  bool               show_base_colors = false;
  bool               show_density_overlay = true;
  int                selected_idx = -1;
  int                hovered_idx = -1;
  bool               dragging_pin = false;
  QImage             lut_image;
  QImage             density_image;
  std::vector<float> density_grid;
  int                density_res = 0;

  std::optional<glm::vec2> drop_preview_norm;
};

} // namespace hesiod
