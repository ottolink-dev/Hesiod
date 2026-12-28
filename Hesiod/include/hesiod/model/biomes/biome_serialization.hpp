/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include "highmap/world/biome/biome.hpp"
#include "highmap/world/biome/biome_lut.hpp"

#include "hesiod/model/biomes/biome_surface_style.hpp"

namespace hesiod
{

/**
 * @struct BiomeScalarDef
 * @brief Registry entry describing a named scalar parameter shared across biomes.
 */
struct BiomeScalarDef
{
  std::string key = "";
  std::string label = "";
  float       min_val = 0.0f;
  float       max_val = 1.0f;
  float       default_val = 0.0f;
  bool        is_builtin = false;
};

/**
 * @struct BiomeRecord
 * @brief Persistent biome asset stored in the global BiomeLibraryManager.
 */
struct BiomeRecord
{
  std::string              id = "";
  hmap::Biome              biome;
  std::vector<std::string> tags;
  std::optional<glm::vec3> display_color;
  BiomeSurfaceStyle        surface;
  bool                     is_bundled = false;
};

/**
 * @struct BiomeLutEntryData
 * @brief One biome entry inside a 2D BiomeLUT (embedded snapshot + optional
 * source reference back to a library biome).
 */
struct BiomeLutEntryData
{
  hmap::Biome              biome;
  std::string              source_id = "";
  bool                     modified = false;
  glm::vec2                centroid = {0.5f, 0.5f};
  float                    weight = 1.0f;
  std::optional<glm::vec3> display_color;
  BiomeSurfaceStyle        surface;
};

/**
 * @struct BiomeLutData
 * @brief Serializable 2D BiomeLUT layout stored on BiomeMap nodes and as
 * reusable templates in BiomeLibraryManager.
 */
struct BiomeLutData
{
  std::string                    id = "";
  std::string                    name = "Custom LUT";
  std::string                    x_label = "Temperature";
  std::string                    y_label = "Moisture";
  std::vector<BiomeLutEntryData> entries;
  bool                           is_bundled = false;
};

// --- Helpers

glm::vec3 get_biome_display_color(const BiomeRecord &record);
glm::vec3 get_entry_display_color(const BiomeLutEntryData &entry);

BiomeLutEntryData make_lut_entry_from_record(const BiomeRecord &record,
                                             const glm::vec2   &centroid,
                                             float              weight = 1.0f);

hmap::BiomeLUT to_hmap_lut(const BiomeLutData &data);

// --- JSON serialization

nlohmann::json biome_colors_to_json(const hmap::BiomeColors &colors);
void           biome_colors_from_json(const nlohmann::json &j, hmap::BiomeColors &colors);

nlohmann::json biome_to_json(const hmap::Biome &biome);
void           biome_from_json(const nlohmann::json &j, hmap::Biome &biome);

nlohmann::json biome_scalar_def_to_json(const BiomeScalarDef &def);
void           biome_scalar_def_from_json(const nlohmann::json &j, BiomeScalarDef &def);

nlohmann::json biome_record_to_json(const BiomeRecord &record);
void           biome_record_from_json(const nlohmann::json &j, BiomeRecord &record);

nlohmann::json biome_lut_entry_to_json(const BiomeLutEntryData &entry);
void biome_lut_entry_from_json(const nlohmann::json &j, BiomeLutEntryData &entry);

nlohmann::json biome_lut_data_to_json(const BiomeLutData &data);
void           biome_lut_data_from_json(const nlohmann::json &j, BiomeLutData &data);

std::string  biome_lut_data_to_string(const BiomeLutData &data);
BiomeLutData biome_lut_data_from_string(const std::string &str);

} // namespace hesiod
