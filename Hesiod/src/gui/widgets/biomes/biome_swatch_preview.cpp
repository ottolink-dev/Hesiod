/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QPainter>
#include <QPainterPath>

#include "highmap/array.hpp"
#include "highmap/colorize.hpp"
#include "highmap/primitives/coherent_noise.hpp"
#include "highmap/range.hpp"
#include "highmap/shadows.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/biomes/biome_swatch_preview.hpp"

namespace hesiod
{

namespace
{

constexpr int PATCH_RES = 128;

struct SyntheticPatch
{
  hmap::Array z;
  hmap::Array deposition;
  hmap::Array cover;
  hmap::Array shade;
};

const SyntheticPatch &get_synthetic_patch()
{
  static const SyntheticPatch patch = []()
  {
    SyntheticPatch   p;
    const glm::ivec2 shape{PATCH_RES, PATCH_RES};

    p.z = hmap::noise_fbm(hmap::NoiseType::PERLIN, shape, {3.0f, 3.0f}, 42u, 5);
    hmap::remap(p.z);

    // sculpt a miniature peak with ridges, cliffs, and a broad valley floor
    p.deposition = hmap::Array(shape, 0.0f);
    p.cover = hmap::Array(shape, 0.0f);

    for (int j = 0; j < shape.y; ++j)
    {
      const float v = static_cast<float>(j) / static_cast<float>(shape.y - 1);
      for (int i = 0; i < shape.x; ++i)
      {
        const float u = static_cast<float>(i) / static_cast<float>(shape.x - 1);
        const float dx = u - 0.5f;
        const float dy = v - 0.52f;
        const float r = std::sqrt(dx * dx + dy * dy);
        const float dome = std::max(0.0f, 1.0f - 1.55f * r);
        const float ridge = std::abs(std::sin(u * 6.0f + v * 3.0f)) * 0.16f;

        p.z(i,
            j) = std::clamp(0.15f + 0.65f * dome + 0.35f * p.z(i, j) + ridge, 0.0f, 1.0f);
        p.deposition(i, j) = std::clamp((0.35f - p.z(i, j)) * 2.2f, 0.0f, 1.0f);
        p.cover(i, j) = std::clamp((p.z(i, j) - 0.78f) * 4.5f, 0.0f, 1.0f);
      }
    }

    hmap::remap(p.z, 0.0f, 1.0f);
    p.shade = hmap::hillshade(p.z, 315.0f, 38.0f, 12.0f);
    hmap::remap(p.shade, 0.45f, 1.15f);

    return p;
  }();

  return patch;
}

QColor glm_to_qcolor(const glm::vec3 &c)
{
  return QColor(static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f));
}

} // namespace

BiomeSwatchPreview::BiomeSwatchPreview(QWidget *parent) : QWidget(parent)
{
  this->setMinimumSize(140, 140);
  this->setMaximumHeight(180);
  this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  this->render_preview();
}

QSize BiomeSwatchPreview::sizeHint() const { return QSize(180, 150); }

void BiomeSwatchPreview::set_biome(const hmap::Biome &new_biome)
{
  this->biome = new_biome;
  this->render_preview();
  this->update();
}

void BiomeSwatchPreview::render_preview()
{
  const SyntheticPatch &patch = get_synthetic_patch();

  hmap::TerrainTextureParams params;
  params.base = this->biome.colors.base;
  params.dry = this->biome.colors.dry;
  params.subsoil = this->biome.colors.subsoil;
  params.sediment = this->biome.colors.sediment;
  params.cliff = this->biome.colors.cliff;
  params.ridge = this->biome.colors.ridge;
  params.cover = this->biome.colors.cover;
  params.rock_talus = 3.0f / static_cast<float>(PATCH_RES);
  params.snow_line = 0.80f;
  params.snow_amount = 0.9f;
  params.ir_region = 4;

  const hmap::Texture tex = hmap::terrain_texture(patch.z,
                                                  &patch.deposition,
                                                  &patch.cover,
                                                  params);

  this->preview_image = QImage(PATCH_RES, PATCH_RES, QImage::Format_RGB888);

  if (tex.channels.size() < 3)
  {
    this->preview_image.fill(glm_to_qcolor(this->biome.colors.base));
    return;
  }

  for (int j = 0; j < PATCH_RES; ++j)
  {
    const int py = PATCH_RES - 1 - j;
    uchar    *scan = this->preview_image.scanLine(py);

    for (int i = 0; i < PATCH_RES; ++i)
    {
      const float s = patch.shade(i, j);
      const float r = std::clamp(tex.channels[0](i, j) * s, 0.0f, 1.0f);
      const float g = std::clamp(tex.channels[1](i, j) * s, 0.0f, 1.0f);
      const float b = std::clamp(tex.channels[2](i, j) * s, 0.0f, 1.0f);

      scan[3 * i + 0] = static_cast<uchar>(r * 255.0f);
      scan[3 * i + 1] = static_cast<uchar>(g * 255.0f);
      scan[3 * i + 2] = static_cast<uchar>(b * 255.0f);
    }
  }
}

void BiomeSwatchPreview::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const QRectF    full = this->rect().adjusted(1, 1, -1, -1);
  constexpr qreal strip_h = 12.0;
  const QRectF img_rect(full.left(), full.top(), full.width(), full.height() - strip_h);
  const QRectF strip_rect(full.left(), img_rect.bottom(), full.width(), strip_h);

  QPainterPath clip;
  clip.addRoundedRect(full, 6.0, 6.0);

  p.save();
  p.setClipPath(clip);

  if (!this->preview_image.isNull())
    p.drawImage(img_rect, this->preview_image);

  // 7-role color strip along the bottom edge
  const glm::vec3 roles[7] = {
      this->biome.colors.base,
      this->biome.colors.dry,
      this->biome.colors.subsoil,
      this->biome.colors.sediment,
      this->biome.colors.cliff,
      this->biome.colors.ridge,
      this->biome.colors.cover,
  };

  const qreal seg_w = strip_rect.width() / 7.0;
  for (int k = 0; k < 7; ++k)
  {
    const QRectF seg(strip_rect.left() + k * seg_w,
                     strip_rect.top(),
                     seg_w + 0.5,
                     strip_rect.height());
    p.fillRect(seg, glm_to_qcolor(roles[k]));
  }

  p.restore();

  p.setPen(QPen(HSD_CTX.app_settings.colors.border, 1.0));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(full, 6.0, 6.0);
}

} // namespace hesiod
