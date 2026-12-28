/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>
#include <fstream>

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

void BiomeSwatchPreview::set_biome(const hmap::Biome       &new_biome,
                                   const BiomeSurfaceStyle &new_style)
{
  this->biome = new_biome;
  this->surface_style = new_style;
  this->render_preview();
  this->update();
}

void BiomeSwatchPreview::render_preview()
{
  const SyntheticPatch &patch = get_synthetic_patch();

  this->preview_image = QImage(PATCH_RES, PATCH_RES, QImage::Format_RGB888);

  if (this->surface_style.mode == BiomeSurfaceMode::GRADIENT)
  {
    const auto             stops = this->surface_style.gradient_stops.empty()
                                       ? make_default_gradient_stops(this->biome.colors)
                                       : this->surface_style.gradient_stops;
    std::vector<float>     pos;
    std::vector<glm::vec3> cols;
    for (const auto &s : stops)
    {
      pos.push_back(s.position);
      cols.push_back(s.color);
    }

    hmap::Texture tex = hmap::colorize(patch.z,
                                       0.0f,
                                       1.0f,
                                       pos,
                                       cols,
                                       this->surface_style.gradient_reverse);

    for (int j = 0; j < PATCH_RES; ++j)
    {
      uchar *line = this->preview_image.scanLine(PATCH_RES - 1 - j);
      for (int i = 0; i < PATCH_RES; ++i)
      {
        const float shade = 0.72f + 0.35f * patch.z(i, j);
        line[i * 3 + 0] = static_cast<uchar>(
            std::clamp(tex.channels[0](i, j) * shade, 0.0f, 1.0f) * 255.0f);
        line[i * 3 + 1] = static_cast<uchar>(
            std::clamp(tex.channels[1](i, j) * shade, 0.0f, 1.0f) * 255.0f);
        line[i * 3 + 2] = static_cast<uchar>(
            std::clamp(tex.channels[2](i, j) * shade, 0.0f, 1.0f) * 255.0f);
      }
    }
    return;
  }

  if (this->surface_style.mode == BiomeSurfaceMode::TEXTURE &&
      !this->surface_style.image_path.empty())
  {
    std::ifstream f(this->surface_style.image_path);
    if (f.good())
    {
      hmap::Texture img(this->surface_style.image_path, true);
      if (img.shape.x > 0 && img.shape.y > 0 && img.channels.size() >= 3)
      {
        const float scale = std::max(0.1f, this->surface_style.uv_scale * 0.5f);
        for (int j = 0; j < PATCH_RES; ++j)
        {
          uchar *line = this->preview_image.scanLine(PATCH_RES - 1 - j);
          for (int i = 0; i < PATCH_RES; ++i)
          {
            const float u = std::fmod((static_cast<float>(i) / PATCH_RES) * scale, 1.0f);
            const float v = std::fmod((static_cast<float>(j) / PATCH_RES) * scale, 1.0f);
            const int   ix = std::clamp(static_cast<int>(u * (img.shape.x - 1)),
                                      0,
                                      img.shape.x - 1);
            const int   iy = std::clamp(static_cast<int>(v * (img.shape.y - 1)),
                                      0,
                                      img.shape.y - 1);
            const float shade = 0.72f + 0.35f * patch.z(i, j);
            line[i * 3 + 0] = static_cast<uchar>(
                std::clamp(img.channels[0](ix, iy) * this->surface_style.tint.r * shade,
                           0.0f,
                           1.0f) *
                255.0f);
            line[i * 3 + 1] = static_cast<uchar>(
                std::clamp(img.channels[1](ix, iy) * this->surface_style.tint.g * shade,
                           0.0f,
                           1.0f) *
                255.0f);
            line[i * 3 + 2] = static_cast<uchar>(
                std::clamp(img.channels[2](ix, iy) * this->surface_style.tint.b * shade,
                           0.0f,
                           1.0f) *
                255.0f);
          }
        }
        return;
      }
    }
  }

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

  hmap::Texture tex;
  bool          used_gpu_shader = false;

  try
  {
    tex = hmap::terrain_texture(patch.z, &patch.deposition, &patch.cover, params);
    used_gpu_shader = (tex.channels.size() >= 3);
  }
  catch (const std::exception &)
  {
    // fallback to CPU preview when OpenCL is unavailable (e.g. headless tests)
    used_gpu_shader = false;
  }

  this->preview_image = QImage(PATCH_RES, PATCH_RES, QImage::Format_RGB888);

  if (used_gpu_shader)
  {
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
    return;
  }

  // pure-CPU fallback blend across all 7 surface roles
  for (int j = 0; j < PATCH_RES; ++j)
  {
    const int py = PATCH_RES - 1 - j;
    uchar    *scan = this->preview_image.scanLine(py);

    for (int i = 0; i < PATCH_RES; ++i)
    {
      const float z = patch.z(i, j);
      const float dep = patch.deposition(i, j);
      const float cov = patch.cover(i, j);

      const int   il = std::max(0, i - 1);
      const int   ir = std::min(PATCH_RES - 1, i + 1);
      const int   jd = std::max(0, j - 1);
      const int   ju = std::min(PATCH_RES - 1, j + 1);
      const float gx = (patch.z(ir, j) - patch.z(il, j)) * 0.5f * PATCH_RES;
      const float gy = (patch.z(i, ju) - patch.z(i, jd)) * 0.5f * PATCH_RES;
      const float slope = std::clamp(std::sqrt(gx * gx + gy * gy) * 0.25f, 0.0f, 1.0f);

      glm::vec3 col = glm::mix(this->biome.colors.base,
                               this->biome.colors.dry,
                               std::clamp(z * 0.8f, 0.0f, 1.0f));
      col = glm::mix(col, this->biome.colors.sediment, dep * 0.65f);
      col = glm::mix(col, this->biome.colors.cliff, slope);
      col = glm::mix(col,
                     this->biome.colors.ridge,
                     std::clamp((z - 0.6f) * 2.0f, 0.0f, 1.0f) * 0.45f);
      col = glm::mix(col, this->biome.colors.cover, cov);

      const float s = patch.shade(i, j);
      scan[3 * i + 0] = static_cast<uchar>(std::clamp(col.r * s, 0.0f, 1.0f) * 255.0f);
      scan[3 * i + 1] = static_cast<uchar>(std::clamp(col.g * s, 0.0f, 1.0f) * 255.0f);
      scan[3 * i + 2] = static_cast<uchar>(std::clamp(col.b * s, 0.0f, 1.0f) * 255.0f);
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
