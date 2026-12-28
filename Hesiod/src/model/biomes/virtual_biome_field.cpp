/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <set>

#include "hesiod/model/biomes/virtual_biome_field.hpp"

namespace hesiod
{

VirtualBiomeField::VirtualBiomeField(glm::ivec2        shape_,
                                     glm::ivec2        tile_shape_,
                                     int               halo_,
                                     hmap::StorageMode storage_mode_)
{
  this->reconfigure(shape_, tile_shape_, halo_, storage_mode_);
}

void VirtualBiomeField::reconfigure(glm::ivec2        shape_,
                                    glm::ivec2        tile_shape_,
                                    int               halo_,
                                    hmap::StorageMode storage_mode_)
{
  this->shape = shape_;
  this->tile_shape = tile_shape_;
  this->halo = halo_;
  this->storage_mode = storage_mode_;

  this->weights.clear();
  this->entries.clear();
}

void VirtualBiomeField::resize_biomes(size_t count)
{
  this->weights.clear();
  this->weights.reserve(count);

  for (size_t k = 0; k < count; ++k)
  {
    this->weights.emplace_back(this->shape,
                               this->tile_shape,
                               this->halo,
                               this->storage_mode);
  }

  this->entries.resize(count);
}

bool VirtualBiomeField::empty() const
{
  return this->shape.x <= 0 || this->shape.y <= 0 || this->weights.empty() ||
         this->weights.size() != this->entries.size();
}

size_t VirtualBiomeField::biome_count() const { return this->entries.size(); }

std::vector<std::string> VirtualBiomeField::collect_scalar_keys() const
{
  std::set<std::string> key_set;

  for (const auto &entry : this->entries)
    for (const auto &[k, _] : entry.biome.scalars)
      key_set.insert(k);

  return std::vector<std::string>(key_set.begin(), key_set.end());
}

int VirtualBiomeField::find_entry_index(const std::string &id_or_label) const
{
  for (size_t k = 0; k < this->entries.size(); ++k)
  {
    if (!this->entries[k].id.empty() && this->entries[k].id == id_or_label)
      return static_cast<int>(k);
  }

  for (size_t k = 0; k < this->entries.size(); ++k)
  {
    if (this->entries[k].label == id_or_label)
      return static_cast<int>(k);
  }

  return -1;
}

std::vector<hmap::VirtualArray *> VirtualBiomeField::weight_ptrs()
{
  std::vector<hmap::VirtualArray *> ptrs;
  ptrs.reserve(this->weights.size());

  for (auto &w : this->weights)
    ptrs.push_back(&w);

  return ptrs;
}

std::vector<const hmap::VirtualArray *> VirtualBiomeField::weight_ptrs() const
{
  std::vector<const hmap::VirtualArray *> ptrs;
  ptrs.reserve(this->weights.size());

  for (const auto &w : this->weights)
    ptrs.push_back(&w);

  return ptrs;
}

void VirtualBiomeField::sync_overlap_buffers()
{
  if (this->empty())
    return;

  for (auto &w : this->weights)
    w.sync_overlap_buffers();
}

size_t VirtualBiomeField::live_memory_bytes() const
{
  if (this->empty())
    return 0;

  size_t total = 0;
  for (const auto &w : this->weights)
    total += w.live_memory_bytes();

  return total;
}

std::vector<uint8_t> VirtualBiomeField::to_preview_img_8bit(
    glm::ivec2               img_shape,
    const hmap::ComputeMode &cm) const
{
  if (this->empty() || img_shape.x <= 0 || img_shape.y <= 0)
    return {};

  const size_t             n_biomes = this->entries.size();
  std::vector<hmap::Array> small_weights;
  small_weights.reserve(n_biomes);

  for (size_t k = 0; k < n_biomes; ++k)
    small_weights.push_back(this->weights[k].to_array(img_shape, cm));

  std::vector<uint8_t> img(static_cast<size_t>(img_shape.x) *
                               static_cast<size_t>(img_shape.y) * 3,
                           0);

  for (int j = 0; j < img_shape.y; ++j)
    for (int i = 0; i < img_shape.x; ++i)
    {
      glm::vec3 col(0.0f);
      for (size_t k = 0; k < n_biomes; ++k)
        col += small_weights[k](i, j) * this->entries[k].display_color;

      const size_t idx = (static_cast<size_t>(img_shape.y - 1 - j) *
                              static_cast<size_t>(img_shape.x) +
                          static_cast<size_t>(i)) *
                         3;
      img[idx + 0] = static_cast<uint8_t>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f);
      img[idx + 1] = static_cast<uint8_t>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f);
      img[idx + 2] = static_cast<uint8_t>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f);
    }

  return img;
}

} // namespace hesiod
