/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion/strata_erosion.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/gpu_fallback.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN           = "input";
constexpr const char *P_MASK         = "mask";
constexpr const char *P_DX           = "dx";
constexpr const char *P_DY           = "dy";
constexpr const char *P_OUT          = "output";
constexpr const char *P_UPLIFT_MAP   = "uplift_map";
constexpr const char *P_BASIN_ID_MAP = "basin_id_map";

constexpr const char *A_AMPLITUDE         = "amplitude";
constexpr const char *A_TILT_AMPLITUDE    = "tilt_amplitude";
constexpr const char *A_SEED              = "seed";
constexpr const char *A_PREFILTER_RADIUS  = "prefilter_radius";
constexpr const char *A_SCARP_RADIUS      = "scarp_radius";
constexpr const char *A_MIN_AREA_FRACTION = "min_area_fraction";
constexpr const char *A_INVERT_TERRAIN    = "invert_terrain";
constexpr const char *A_FAST_APPROX       = "fast_approx";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_basin_uplift_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DX);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DY);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_UPLIFT_MAP, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_BASIN_ID_MAP, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Main");
  add_float(node, A_AMPLITUDE, "Amplitude", 0.1f, 0.f, 1.f);
  add_float(node, A_TILT_AMPLITUDE, "Tilt Amplitude", 0.f, 0.f, 1.f);
  add_seed(node, A_SEED, "Seed");

  node.set_current_category("Basin Segmentation");
  add_float(node, A_PREFILTER_RADIUS, "Prefilter Radius", 0.03f, 0.f, 0.5f);
  add_float(node, A_SCARP_RADIUS, "Scarp Radius", 0.015f, 0.f, 0.2f);
  add_float(node, A_MIN_AREA_FRACTION, "Min Area Fraction", 0.25f, 0.f, 1.f);
  add_bool(node, A_INVERT_TERRAIN, "Invert Terrain", false);
  add_bool(node, A_FAST_APPROX, "Fast Approximation", false);
  // clang-format on

  setup_default_noise(node, {.noise_amp = 0.015f, .kw = 8.f, .smoothness = 0.2f});
  setup_pre_process_mask_attributes(node);
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_basin_uplift_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in           = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_mask         = node.get_value_ref<hmap::VirtualArray>(P_MASK);
  const auto *p_dx           = node.get_value_ref<hmap::VirtualArray>(P_DX);
  const auto *p_dy           = node.get_value_ref<hmap::VirtualArray>(P_DY);
  auto       *p_out          = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  auto       *p_uplift_map   = node.get_value_ref<hmap::VirtualArray>(P_UPLIFT_MAP);
  auto       *p_basin_id_map = node.get_value_ref<hmap::VirtualArray>(P_BASIN_ID_MAP);

  if (!p_in || !p_out)
    return;

  // --- Parameters

  const float         amplitude      = node.val<float>(A_AMPLITUDE);
  const float         tilt_amplitude = node.val<float>(A_TILT_AMPLITUDE);
  const std::uint32_t seed           = static_cast<std::uint32_t>(node.val<int>(A_SEED));
  const int           prefilter_ir   = node.val_pixel_radius(A_PREFILTER_RADIUS, 0);
  const int           scarp_ir       = node.val_pixel_radius(A_SCARP_RADIUS, 0);
  const float         min_area_fraction = node.val<float>(A_MIN_AREA_FRACTION);
  const bool          invert_terrain    = node.val<bool>(A_INVERT_TERRAIN);
  const bool          fast_approx       = node.val<bool>(A_FAST_APPROX);

  // --- Prepare mask

  hmap::VirtualArray mask_default = pre_process_mask(node, p_mask, *p_in);
  if (!mask_default.empty())
    p_mask = &mask_default;

  // --- Resolve default noise for domain warp

  hmap::VirtualArray noise_default_x(CONFIG(node));
  hmap::VirtualArray noise_default_y(CONFIG(node));

  generate_noise(node, p_dx, noise_default_x, 0);
  generate_noise(node, p_dy, noise_default_y, 1);

  // --- Compute

  hmap::for_each_tile(
      {p_in, p_dx, p_dy, p_mask},
      {p_out, p_uplift_map, p_basin_id_map},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_in, pa_dx, pa_dy, pa_mask]   = unpack<4>(p_arrays_in);
        auto [pa_out, pa_uplift, pa_basin_id] = unpack<3>(p_arrays_out);

        // the GPU version is always exact, "fast approximation" is for the CPU
        compute_gpu_or_cpu(
            node,
            [&]()
            {
              *pa_out = hmap::gpu::basin_uplift(*pa_in,
                                                pa_mask,
                                                amplitude,
                                                seed,
                                                prefilter_ir,
                                                scarp_ir,
                                                tilt_amplitude,
                                                min_area_fraction,
                                                invert_terrain,
                                                pa_dx,
                                                pa_dy,
                                                pa_uplift,
                                                pa_basin_id);
            },
            [&]()
            {
              *pa_out = hmap::basin_uplift(*pa_in,
                                           pa_mask,
                                           amplitude,
                                           seed,
                                           prefilter_ir,
                                           scarp_ir,
                                           tilt_amplitude,
                                           min_area_fraction,
                                           invert_terrain,
                                           fast_approx,
                                           pa_dx,
                                           pa_dy,
                                           pa_uplift,
                                           pa_basin_id);
            });
      },
      node.cfg().cm_single_array);

  // --- Post-process

  p_out->sync_overlap_buffers();

  if (p_uplift_map)
    p_uplift_map->sync_overlap_buffers();

  if (p_basin_id_map)
    p_basin_id_map->sync_overlap_buffers();

  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
