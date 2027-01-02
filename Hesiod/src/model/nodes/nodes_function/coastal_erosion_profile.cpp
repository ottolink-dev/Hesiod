/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/gpu_fallback.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_Z_IN     = "elevation_in";
constexpr const char *P_DEPTH_IN = "water_depth_in";
constexpr const char *P_NOISE    = "noise";
constexpr const char *P_MASK     = "mask";

constexpr const char *P_Z_OUT      = "elevation";
constexpr const char *P_DEPTH_OUT  = "water_depth";
constexpr const char *P_SHORE_MASK = "shore_mask";
constexpr const char *P_SCARP_MASK = "scarp_mask";

constexpr const char *A_GROUND_EXTENT          = "shore_ground_extent";
constexpr const char *A_WATER_RATIO            = "shore_water_extent_ratio";
constexpr const char *A_SCARP_RATIO            = "scarp_extent_ratio";
constexpr const char *A_SLOPE                  = "slope_shore";
constexpr const char *A_POST_FILTER            = "apply_post_filter";
constexpr const char *A_POST_FILTER_ITERATIONS = "post_filter_iterations";
constexpr const char *A_SOLID_SHORE_MASK       = "solid_shore_mask";
constexpr const char *A_SCARP_MASK_RATIO       = "scarp_mask_ratio";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_coastal_erosion_profile_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_Z_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DEPTH_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);

  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_Z_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_DEPTH_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SHORE_MASK, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SCARP_MASK, CONFIG(node));

  // --- Attributes

  // clang-format off
  add_float(node, A_GROUND_EXTENT, "Ground Shore Width", 0.03f, 0.f, 0.2f);
  add_float(node, A_WATER_RATIO, "Water Shore Width Ratio", 10.f, 0.f, 10.f);
  add_float(node, A_SCARP_RATIO, "Scarp Extent", 0.9f, 0.f, 1.f);
  add_float(node, A_SLOPE, "Shore Slope", 0.5f, 0.f, 8.f);
  add_bool(node, A_POST_FILTER, "Enable Shore Smoothing", true);
  add_int(node, A_POST_FILTER_ITERATIONS, "Iterations", 10, 1, 32);
  add_bool(node, A_SOLID_SHORE_MASK, "Solid Shore Mask", true);
  add_float(node, A_SCARP_MASK_RATIO, "Scarp Mask Transition", 0.2f, 0.f, 1.f);
  // clang-format on

  set_enabled_by(node, A_POST_FILTER, {A_POST_FILTER_ITERATIONS});
  set_enabled_by(node, A_SOLID_SHORE_MASK, {A_SCARP_MASK_RATIO});

  // --- Attribute(s) order

  setup_default_noise(node, {.noise_amp = 1.f, .kw = 8.f, .smoothness = 0.f});
  setup_pre_process_mask_attributes(node);
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_coastal_erosion_profile_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_z     = node.get_value_ref<hmap::VirtualArray>(P_Z_IN);
  const auto *p_depth = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_IN);
  const auto *p_noise = node.get_value_ref<hmap::VirtualArray>(P_NOISE);
  const auto *p_mask  = node.get_value_ref<hmap::VirtualArray>(P_MASK);

  auto *p_z_out      = node.get_value_ref<hmap::VirtualArray>(P_Z_OUT);
  auto *p_depth_out  = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_OUT);
  auto *p_shore_mask = node.get_value_ref<hmap::VirtualArray>(P_SHORE_MASK);
  auto *p_scarp_mask = node.get_value_ref<hmap::VirtualArray>(P_SCARP_MASK);

  if (!p_z || !p_depth)
    return;

  // --- Params

  // clang-format off
  const auto ground_extent    = node.val<float>(A_GROUND_EXTENT);
  const auto water_ratio      = node.val<float>(A_WATER_RATIO);
  const auto scarp_ratio      = node.val<float>(A_SCARP_RATIO);
  const auto slope            = node.val<float>(A_SLOPE);
  const auto post_filter      = node.val<bool>(A_POST_FILTER);
  const auto iterations       = node.val<int>(A_POST_FILTER_ITERATIONS);
  const auto solid_shore_mask = node.val<bool>(A_SOLID_SHORE_MASK);
  const auto scarp_mask_ratio = node.val<float>(A_SCARP_MASK_RATIO);
  // clang-format on

  int ir_ground = std::max(1, int(ground_extent * p_z->shape.x));
  int ir_water  = int(water_ratio * ir_ground);

  // --- Prepare mask

  hmap::VirtualArray mask_default = pre_process_mask(node, p_mask, *p_z);

  // --- Resolve default noise

  hmap::VirtualArray noise_default(CONFIG(node));
  generate_noise(node, p_noise, noise_default);

  // --- Compute

  hmap::for_each_tile(
      {p_z, p_depth, p_noise, p_mask},
      {p_z_out, p_depth_out, p_shore_mask, p_scarp_mask},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_z, pa_depth, pa_noise, pa_mask] = unpack<4>(p_arrays_in);
        auto [pa_z_out, pa_depth_out, pa_shore_mask, pa_scarp_mask] = unpack<4>(
            p_arrays_out);

        // HighMap divides the slope by the width of the array it is given. This node used
        // to work on tiles, the whole map is now a single array: same slope as before
        const float slope_array = slope * float(pa_z->shape.x) /
                                  mean_tile_width(node.cfg());

        compute_gpu_or_cpu(
            node,
            [&]()
            {
              *pa_z_out     = *pa_z;
              *pa_depth_out = *pa_depth;
              hmap::gpu::coastal_erosion_profile(*pa_z_out,
                                                 pa_mask,
                                                 *pa_depth_out,
                                                 ir_ground,
                                                 ir_water,
                                                 slope_array,
                                                 slope_array,
                                                 scarp_ratio,
                                                 post_filter,
                                                 iterations,
                                                 solid_shore_mask,
                                                 scarp_mask_ratio,
                                                 pa_noise,
                                                 pa_shore_mask,
                                                 pa_scarp_mask);
            },
            [&]()
            {
              *pa_z_out     = *pa_z;
              *pa_depth_out = *pa_depth;
              hmap::coastal_erosion_profile(*pa_z_out,
                                            pa_mask,
                                            *pa_depth_out,
                                            ir_ground,
                                            ir_water,
                                            slope_array,
                                            slope_array,
                                            scarp_ratio,
                                            post_filter,
                                            iterations,
                                            solid_shore_mask,
                                            scarp_mask_ratio,
                                            pa_noise,
                                            pa_shore_mask,
                                            pa_scarp_mask);
            });
      },
      node.cfg().cm_gpu);

  // --- Post-process

  p_z_out->sync_overlap_buffers();
  p_depth_out->sync_overlap_buffers();
  p_shore_mask->sync_overlap_buffers();
  p_scarp_mask->sync_overlap_buffers();
}

} // namespace hesiod
