/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

#include "highmap/math.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_BIOME_FIELD = "biome_field";
constexpr const char *P_MASK        = "mask";

constexpr const char *A_BIOMES    = "biomes";
constexpr const char *A_SHARPNESS = "sharpness";
constexpr const char *A_INVERT    = "invert";

namespace
{

std::string trim_copy(const std::string &s)
{
  size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
    ++start;

  size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
    --end;

  return s.substr(start, end - start);
}

std::string to_lower_copy(std::string s)
{
  std::transform(s.begin(),
                 s.end(),
                 s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::vector<std::string> split_biome_tokens(const std::string &csv)
{
  std::vector<std::string> tokens;
  std::stringstream        ss(csv);
  std::string              item;

  while (std::getline(ss, item, ','))
  {
    std::string trimmed = trim_copy(item);
    if (!trimmed.empty())
      tokens.push_back(to_lower_copy(trimmed));
  }

  return tokens;
}

} // namespace

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_biome_mask_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<VirtualBiomeField>(gnode::PortType::IN, P_BIOME_FIELD);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_MASK, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Selection");
  add_string(node, A_BIOMES, "Biomes (comma-separated)", "", false);
  add_float(node, A_SHARPNESS, "Sharpness", 1.0f, 0.01f, 10.0f);
  add_bool(node, A_INVERT, "Invert", false);
  // clang-format on

  setup_post_process_heightmap_attributes(
      node,
      {.add_mix = false, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_biome_mask_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_bf   = node.get_value_ref<VirtualBiomeField>(P_BIOME_FIELD);
  auto       *p_mask = node.get_value_ref<hmap::VirtualArray>(P_MASK);

  if (!p_mask)
    return;

  if (!p_bf || p_bf->empty())
  {
    p_mask->fill(0.0f, node.cfg().cm_cpu);
    return;
  }

  // --- Parameters

  const std::string biomes_csv = node.val<std::string>(A_BIOMES);
  const float       sharpness  = node.val<float>(A_SHARPNESS);
  const bool        invert     = node.val<bool>(A_INVERT);

  const std::vector<std::string> tokens = split_biome_tokens(biomes_csv);

  std::vector<size_t> selected_indices;
  const size_t        n_biomes = p_bf->biome_count();

  if (tokens.empty())
  {
    // default to first biome when no filter string is provided
    selected_indices.push_back(0);
  }
  else
  {
    for (size_t k = 0; k < n_biomes; ++k)
    {
      const std::string id_low    = to_lower_copy(p_bf->entries[k].id);
      const std::string label_low = to_lower_copy(p_bf->entries[k].label);

      for (const auto &tok : tokens)
      {
        if (tok == id_low || tok == label_low)
        {
          selected_indices.push_back(k);
          break;
        }
      }
    }
  }

  if (selected_indices.empty())
  {
    p_mask->fill(invert ? 1.0f : 0.0f, node.cfg().cm_cpu);
    return;
  }

  // --- Compute

  std::vector<const hmap::VirtualArray *> in_ptrs;
  in_ptrs.reserve(selected_indices.size());
  for (size_t idx : selected_indices)
    in_ptrs.push_back(&p_bf->weights[idx]);

  hmap::for_each_tile(
      in_ptrs,
      {p_mask},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        hmap::Array *pa_out = p_arrays_out[0];
        if (!pa_out)
          return;

        const glm::ivec2 shape = pa_out->shape;

        for (int j = 0; j < shape.y; ++j)
          for (int i = 0; i < shape.x; ++i)
          {
            float sum = 0.0f;
            for (const hmap::Array *pa_w : p_arrays_in)
              if (pa_w)
                sum += (*pa_w)(i, j);

            float v = std::clamp(sum, 0.0f, 1.0f);
            if (sharpness != 1.0f)
              v = hmap::gain(v, sharpness);
            if (invert)
              v = 1.0f - v;

            (*pa_out)(i, j) = v;
          }
      },
      node.cfg().cm_cpu);

  // --- Post-process

  p_mask->sync_overlap_buffers();
  post_process_heightmap(node, *p_mask);
}

} // namespace hesiod
