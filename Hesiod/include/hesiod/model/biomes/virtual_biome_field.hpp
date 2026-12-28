/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/world/biome/biome.hpp"

#include "hesiod/model/biomes/biome_surface_style.hpp"

namespace hesiod
{

/**
 * @struct BiomeFieldEntry
 * @brief Metadata and properties for a single biome slot in a VirtualBiomeField.
 */
struct BiomeFieldEntry
{
  std::string       id = "";
  std::string       label = "";
  glm::vec3         display_color = {0.5f, 0.5f, 0.5f};
  hmap::Biome       biome;
  BiomeSurfaceStyle surface;
};

/**
 * @struct VirtualBiomeField
 * @brief Weight-centric tiled biome partition storing one normalized spatial
 * weight VirtualArray per biome entry alongside each biome's metadata, colors,
 * and scalar properties.
 */
struct VirtualBiomeField
{
  // --- Spatial biome weights (one normalized VirtualArray per entry)

  std::vector<hmap::VirtualArray> weights;

  // --- Biome entry metadata (same size & order as weights)

  std::vector<BiomeFieldEntry> entries;

  // --- Grid configuration

  glm::ivec2        shape = {0, 0};
  glm::ivec2        tile_shape = {0, 0};
  int               halo = 0;
  hmap::StorageMode storage_mode = hmap::StorageMode::VA_RAM;

  // --- Constructors

  VirtualBiomeField() = default;

  VirtualBiomeField(glm::ivec2        shape_,
                    glm::ivec2        tile_shape_,
                    int               halo_,
                    hmap::StorageMode storage_mode_);

  // --- Configuration & queries

  void reconfigure(glm::ivec2        shape_,
                   glm::ivec2        tile_shape_,
                   int               halo_,
                   hmap::StorageMode storage_mode_);

  void   resize_biomes(size_t count);
  bool   empty() const;
  size_t biome_count() const;

  std::vector<std::string> collect_scalar_keys() const;
  int                      find_entry_index(const std::string &id_or_label) const;

  std::vector<hmap::VirtualArray *>       weight_ptrs();
  std::vector<const hmap::VirtualArray *> weight_ptrs() const;

  void   sync_overlap_buffers();
  size_t live_memory_bytes() const;

  std::vector<uint8_t> to_preview_img_8bit(glm::ivec2               img_shape,
                                           const hmap::ComputeMode &cm) const;
};

} // namespace hesiod
