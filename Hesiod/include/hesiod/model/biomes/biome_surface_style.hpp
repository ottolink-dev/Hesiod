/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <string>
#include <vector>

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include "highmap/world/biome/biome.hpp"

namespace hesiod
{

enum class BiomeSurfaceMode : int
{
  PALETTE = 0,
  GRADIENT = 1,
  TEXTURE = 2,
};

enum class BiomeGradientDriver : int
{
  ELEVATION = 0,
  SLOPE = 1,
  CUSTOM = 2,
};

enum class BiomeTextureMapping : int
{
  TILE = 0,
  STRETCH = 1,
  QUILT = 2,
};

struct BiomeGradientStop
{
  float     position = 0.0f;
  glm::vec3 color = {0.5f, 0.5f, 0.5f};
};

/**
 * @struct BiomeSurfaceStyle
 * @brief Declarative per-biome surface appearance supporting Terrain Palette,
 * ColorizeGradient variations, or PNG image textures.
 */
struct BiomeSurfaceStyle
{
  BiomeSurfaceMode mode = BiomeSurfaceMode::PALETTE;

  // --- Gradient mode

  std::string                    gradient_preset = "";
  std::vector<BiomeGradientStop> gradient_stops;
  BiomeGradientDriver            gradient_driver = BiomeGradientDriver::ELEVATION;
  bool                           gradient_reverse = false;
  float                          gradient_noise_jitter = 0.0f;

  // --- Image texture (PNG) mode

  std::string         image_path = "";
  BiomeTextureMapping texture_mapping = BiomeTextureMapping::TILE;
  float               uv_scale = 4.0f;
  float               rotation_deg = 0.0f;
  glm::vec3           tint = {1.0f, 1.0f, 1.0f};

  // --- Height-aware blending bias

  float blend_height_bias = 0.0f;
};

// --- Helpers

std::vector<BiomeGradientStop> make_default_gradient_stops(const hmap::BiomeColors &c);

const char         *biome_surface_mode_to_string(BiomeSurfaceMode mode);
BiomeSurfaceMode    biome_surface_mode_from_string(const std::string &str);
const char         *biome_gradient_driver_to_string(BiomeGradientDriver driver);
BiomeGradientDriver biome_gradient_driver_from_string(const std::string &str);
const char         *biome_texture_mapping_to_string(BiomeTextureMapping mapping);
BiomeTextureMapping biome_texture_mapping_from_string(const std::string &str);

// --- JSON serialization

nlohmann::json biome_surface_style_to_json(const BiomeSurfaceStyle &style);
void biome_surface_style_from_json(const nlohmann::json &j, BiomeSurfaceStyle &style);

} // namespace hesiod
