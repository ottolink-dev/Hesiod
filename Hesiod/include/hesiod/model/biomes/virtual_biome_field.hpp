/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/vec2.hpp>

#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

namespace hesiod
{

/**
 * @struct VirtualBiomeField
 * @brief Tiled virtual equivalent of hmap::BiomeField storing spatially varying
 * 3-channel RGB surface role maps and named scalar maps across graph tiles.
 */
struct VirtualBiomeField
{
  static constexpr int ROLE_COUNT = 7;
  static constexpr int COLOR_CHANNEL_COUNT = ROLE_COUNT * 3;

  // --- Surface role RGB maps (3 channels each)

  hmap::VirtualTexture base;
  hmap::VirtualTexture dry;
  hmap::VirtualTexture subsoil;
  hmap::VirtualTexture sediment;
  hmap::VirtualTexture cliff;
  hmap::VirtualTexture ridge;
  hmap::VirtualTexture cover;

  // --- Named scalar maps

  std::unordered_map<std::string, hmap::VirtualArray> scalars;

  // --- Metadata

  std::vector<std::string> biome_labels;
  glm::ivec2               shape = {0, 0};
  glm::ivec2               tile_shape = {0, 0};
  int                      halo = 0;
  hmap::StorageMode        storage_mode = hmap::StorageMode::VA_RAM;

  // --- Constructors

  VirtualBiomeField() = default;

  VirtualBiomeField(glm::ivec2        shape_,
                    glm::ivec2        tile_shape_,
                    int               halo_,
                    hmap::StorageMode storage_mode_)
  {
    this->reconfigure(shape_, tile_shape_, halo_, storage_mode_);
  }

  // --- Configuration & queries

  void reconfigure(glm::ivec2        shape_,
                   glm::ivec2        tile_shape_,
                   int               halo_,
                   hmap::StorageMode storage_mode_)
  {
    this->shape = shape_;
    this->tile_shape = tile_shape_;
    this->halo = halo_;
    this->storage_mode = storage_mode_;

    this->base = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->dry = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->subsoil = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->sediment = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->cliff = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->ridge = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);
    this->cover = hmap::VirtualTexture(shape_, tile_shape_, halo_, 3, storage_mode_);

    this->scalars.clear();
  }

  bool empty() const
  {
    return this->shape.x <= 0 || this->shape.y <= 0 || this->base.channels() < 3;
  }

  hmap::VirtualArray &ensure_scalar(const std::string &key)
  {
    auto it = this->scalars.find(key);
    if (it != this->scalars.end())
      return it->second;

    auto [inserted, _] = this->scalars.emplace(key,
                                               hmap::VirtualArray(this->shape,
                                                                  this->tile_shape,
                                                                  this->halo,
                                                                  this->storage_mode));
    return inserted->second;
  }

  std::vector<hmap::VirtualArray *> color_channels_ptr()
  {
    std::vector<hmap::VirtualArray *> ptrs;
    ptrs.reserve(COLOR_CHANNEL_COUNT);

    auto append_role = [&ptrs](hmap::VirtualTexture &tex)
    {
      for (int c = 0; c < 3 && c < tex.channels(); ++c)
        ptrs.push_back(&tex.channel(c));
    };

    append_role(this->base);
    append_role(this->dry);
    append_role(this->subsoil);
    append_role(this->sediment);
    append_role(this->cliff);
    append_role(this->ridge);
    append_role(this->cover);

    return ptrs;
  }

  std::vector<const hmap::VirtualArray *> color_channels_ptr() const
  {
    std::vector<const hmap::VirtualArray *> ptrs;
    ptrs.reserve(COLOR_CHANNEL_COUNT);

    auto append_role = [&ptrs](const hmap::VirtualTexture &tex)
    {
      for (int c = 0; c < 3 && c < tex.channels(); ++c)
        ptrs.push_back(&tex.channel(c));
    };

    append_role(this->base);
    append_role(this->dry);
    append_role(this->subsoil);
    append_role(this->sediment);
    append_role(this->cliff);
    append_role(this->ridge);
    append_role(this->cover);

    return ptrs;
  }

  void sync_overlap_buffers()
  {
    if (this->empty())
      return;

    this->base.sync_overlap_buffers();
    this->dry.sync_overlap_buffers();
    this->subsoil.sync_overlap_buffers();
    this->sediment.sync_overlap_buffers();
    this->cliff.sync_overlap_buffers();
    this->ridge.sync_overlap_buffers();
    this->cover.sync_overlap_buffers();

    for (auto &[_, arr] : this->scalars)
      arr.sync_overlap_buffers();
  }

  size_t live_memory_bytes() const
  {
    if (this->empty())
      return 0;

    size_t total = 0;
    total += this->base.live_memory_bytes();
    total += this->dry.live_memory_bytes();
    total += this->subsoil.live_memory_bytes();
    total += this->sediment.live_memory_bytes();
    total += this->cliff.live_memory_bytes();
    total += this->ridge.live_memory_bytes();
    total += this->cover.live_memory_bytes();

    for (const auto &[_, arr] : this->scalars)
      total += arr.live_memory_bytes();

    return total;
  }
};

} // namespace hesiod
