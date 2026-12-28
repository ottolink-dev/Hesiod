/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <string>
#include <vector>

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
constexpr const char *P_OUTPUT      = "output";

constexpr const char *A_SCALAR_KEY    = "scalar_key";
constexpr const char *A_DEFAULT_VALUE = "default_value";
constexpr const char *A_GAIN          = "gain";
constexpr const char *A_OFFSET        = "offset";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_biome_scalar_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<VirtualBiomeField>(gnode::PortType::IN, P_BIOME_FIELD);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUTPUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Scalar");
  add_string(node, A_SCALAR_KEY, "Scalar Key", "tree_density", false);
  add_float(node, A_DEFAULT_VALUE, "Default Value", 0.0f, -10.0f, 10.0f);
  add_float(node, A_GAIN, "Multiplier", 1.0f, -10.0f, 10.0f);
  add_float(node, A_OFFSET, "Offset", 0.0f, -10.0f, 10.0f);
  // clang-format on

  setup_post_process_heightmap_attributes(
      node,
      {.add_mix = false, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_biome_scalar_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_bf  = node.get_value_ref<VirtualBiomeField>(P_BIOME_FIELD);
  auto       *p_out = node.get_value_ref<hmap::VirtualArray>(P_OUTPUT);

  if (!p_out)
    return;

  if (!p_bf || p_bf->empty())
  {
    p_out->fill(0.0f, node.cfg().cm_cpu);
    return;
  }

  // --- Parameters

  const std::string scalar_key    = node.val<std::string>(A_SCALAR_KEY);
  const float       default_value = node.val<float>(A_DEFAULT_VALUE);
  const float       gain          = node.val<float>(A_GAIN);
  const float       offset        = node.val<float>(A_OFFSET);

  const size_t       n_biomes = p_bf->biome_count();
  std::vector<float> scalar_values(n_biomes, default_value);

  for (size_t k = 0; k < n_biomes; ++k)
  {
    const auto &scalars = p_bf->entries[k].biome.scalars;
    auto        it      = scalars.find(scalar_key);
    if (it != scalars.end())
      scalar_values[k] = it->second;
  }

  // --- Compute

  const auto in_ptrs = p_bf->weight_ptrs();

  hmap::for_each_tile(
      in_ptrs,
      {p_out},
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
            float val = 0.0f;
            for (size_t k = 0; k < n_biomes; ++k)
            {
              const hmap::Array *pa_w = p_arrays_in[k];
              if (pa_w)
                val += (*pa_w)(i, j) * scalar_values[k];
            }

            (*pa_out)(i, j) = val * gain + offset;
          }
      },
      node.cfg().cm_cpu);

  // --- Post-process

  p_out->sync_overlap_buffers();
  post_process_heightmap(node, *p_out);
}

} // namespace hesiod
