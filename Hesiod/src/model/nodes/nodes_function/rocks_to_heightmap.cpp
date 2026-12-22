/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <map>
#include <string>
#include <vector>

#include "highmap/colorize.hpp"
#include "highmap/scatter/scatter_field.hpp"
#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"
#include "highmap/world/rocks/rock_field.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ROCK_FIELD = "rock_field";
constexpr const char *P_HEIGHTMAP  = "heightmap";
constexpr const char *P_ROCK_MAP   = "rock_map";
constexpr const char *P_TEXTURE    = "texture";

constexpr const char *A_SCATTER_SHAPE       = "scatter_shape";
constexpr const char *A_HEIGHT_RADIUS_RATIO = "height_radius_ratio";
constexpr const char *A_SEED                = "seed";

// Color view
constexpr const char *A_COLORING           = "coloring";
constexpr const char *A_ROCK_COLOR         = "rock_color";
constexpr const char *A_GROUND_COLOR       = "ground_color";
constexpr const char *A_HEIGHT_REF         = "height_ref";
constexpr const char *A_TRANSPARENT_GROUND = "transparent_ground";

namespace
{

const std::map<std::string, int> coloring_map = {
    {"Rock Cover", hmap::RockColoring::RKC_COVER},
    {"Rock Depth", hmap::RockColoring::RKC_DEPTH},
    {"Processes", hmap::RockColoring::RKC_PROCESSES}};

} // namespace

void setup_rocks_to_heightmap_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::RockField>(gnode::PortType::IN, P_ROCK_FIELD);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_HEIGHTMAP, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_ROCK_MAP, CONFIG(node));
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_TEXTURE, CONFIG_TEX(node));

  // --- Attributes

  // clang-format off
  add_enum(node, A_SCATTER_SHAPE, "Shape", enum_mappings.scatter_shape_map, "Polygon");
  add_float(node, A_HEIGHT_RADIUS_RATIO, "Height/Radius Ratio", 2.0f, 0.1f, 10.0f);
  add_seed(node, A_SEED, "Seed");

  node.set_current_category("Color View");
  add_enum(node, A_COLORING, "Coloring", coloring_map, "Rock Cover");
  add_color(node, A_ROCK_COLOR, "Rock Color", {0.52f, 0.50f, 0.47f, 1.f});
  add_color(node, A_GROUND_COLOR, "Ground Color", {0.38f, 0.34f, 0.28f, 1.f});
  add_float(node, A_HEIGHT_REF, "Reference Height", 0.004f, 0.0001f, 0.2f, "{:.2e}", /* log */ true);
  add_bool(node, A_TRANSPARENT_GROUND, "Transparent Ground", false);
  // clang-format on

  setup_post_process_heightmap_attributes(
      node,
      {.add_mix = false, .remap_active_state = false});
}

void compute_rocks_to_heightmap_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  hmap::RockField    *p_in_rocks   = node.get_value_ref<hmap::RockField>(P_ROCK_FIELD);
  hmap::VirtualArray *p_out_height = node.get_value_ref<hmap::VirtualArray>(P_HEIGHTMAP);
  hmap::VirtualArray *p_out_rock_map = node.get_value_ref<hmap::VirtualArray>(P_ROCK_MAP);
  hmap::VirtualTexture *p_tex = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);

  if (!p_in_rocks)
    return;

  // --- Parameters

  const auto shape_type = static_cast<hmap::ScatterShape>(node.val<int>(A_SCATTER_SHAPE));
  const auto height_radius_ratio = node.val<float>(A_HEIGHT_RADIUS_RATIO);
  const auto seed                = static_cast<uint32_t>(node.val<int>(A_SEED));

  const auto      coloring           = node.val_enum<hmap::RockColoring>(A_COLORING);
  const glm::vec4 rock_color         = node.val<glm::vec4>(A_ROCK_COLOR);
  const glm::vec4 ground_color       = node.val<glm::vec4>(A_GROUND_COLOR);
  const float     height_ref         = node.val<float>(A_HEIGHT_REF);
  const bool      transparent_ground = node.val<bool>(A_TRANSPARENT_GROUND);

  // --- Convert RockField to Heightmap, Rock Map & Color View

  std::vector<hmap::VirtualArray *> outputs = {p_out_height, p_out_rock_map};

  if (p_tex)
  {
    std::vector<hmap::VirtualArray *> tex_channels = p_tex->channels_ptr();
    outputs.insert(outputs.end(), tex_channels.begin(), tex_channels.end());
  }

  hmap::for_each_tile(
      {},
      outputs,
      [&](std::vector<const hmap::Array *>,
          std::vector<hmap::Array *> p_arrays_out,
          const hmap::UvTile        &region)
      {
        hmap::Array *pa_height   = p_arrays_out[0];
        hmap::Array *pa_rock_map = p_arrays_out[1];

        hmap::Array  rock_map_local;
        hmap::Array *p_rock_map_target = pa_rock_map
                                             ? pa_rock_map
                                             : (p_tex ? &rock_map_local : nullptr);

        hmap::Array rock_elevation = p_in_rocks->to_heightmap(region.shape,
                                                              shape_type,
                                                              height_radius_ratio,
                                                              std::nullopt,
                                                              p_rock_map_target,
                                                              seed,
                                                              region.uv_rect);

        if (p_tex)
        {
          hmap::Texture tex = hmap::rock_colorize(
              rock_elevation,
              rock_elevation,
              *p_rock_map_target,
              height_ref,
              0.7f,
              coloring,
              nullptr,
              {rock_color.r, rock_color.g, rock_color.b},
              {ground_color.r, ground_color.g, ground_color.b},
              region,
              transparent_ground);

          for (size_t ch = 0; ch < tex.channels.size(); ++ch)
            *p_arrays_out[2 + ch] = std::move(tex.channels[ch]);
        }

        if (pa_height)
          *pa_height = std::move(rock_elevation);
      },
      node.cfg().cm_cpu);

  if (p_tex)
    p_tex->sync_overlap_buffers();

  post_process_heightmap(node, *p_out_height);
}

} // namespace hesiod
