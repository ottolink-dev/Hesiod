/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QImage>
#include <QWidget>

#include "highmap/world/biome/biome.hpp"

#include "hesiod/model/biomes/biome_surface_style.hpp"

namespace hesiod
{

/**
 * @class BiomeSwatchPreview
 * @brief Renders a miniature sunlit procedural mountain swatch using HighMap's
 * terrain_texture so the user can visually judge all 7 BiomeColors together.
 */
class BiomeSwatchPreview : public QWidget
{
  Q_OBJECT

public:
  explicit BiomeSwatchPreview(QWidget *parent = nullptr);

  void  set_biome(const hmap::Biome       &biome,
                  const BiomeSurfaceStyle &style = BiomeSurfaceStyle{});
  QSize sizeHint() const override;

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  void render_preview();

  hmap::Biome       biome;
  BiomeSurfaceStyle surface_style;
  QImage            preview_image;
};

} // namespace hesiod
