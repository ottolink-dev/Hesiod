/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QImage>
#include <QWidget>

#include "highmap/world/biome/biome.hpp"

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

  void set_biome(const hmap::Biome &biome);

protected:
  QSize sizeHint() const override;
  void  paintEvent(QPaintEvent *event) override;

private:
  void render_preview();

  hmap::Biome biome;
  QImage      preview_image;
};

} // namespace hesiod
