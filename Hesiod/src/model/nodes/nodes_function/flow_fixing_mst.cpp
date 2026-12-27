/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/hydrology/hydrology.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN      = "input";
constexpr const char *P_NOISE_R = "noise_r";
constexpr const char *P_OUT     = "output";

constexpr const char *A_SEED                     = "seed";
constexpr const char *A_CONTROL_POINTS_DENSITY   = "control_points_density";
constexpr const char *A_RIVERBED_SLOPE           = "riverbed_slope";
constexpr const char *A_ELEVATION_RATIO          = "elevation_ratio";
constexpr const char *A_DISTANCE_EXPONENT        = "distance_exponent";
constexpr const char *A_UPWARD_PENALIZATION      = "upward_penalization";
constexpr const char *A_MINIMUM_DEPTH            = "minimum_depth";
constexpr const char *A_MERGING_RADIUS           = "merging_radius";
constexpr const char *A_RADIAL_PROFILE           = "radial_profile";
constexpr const char *A_RADIAL_PROFILE_PARAMETER = "radial_profile_parameter";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_flow_fixing_mst_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE_R);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Pathfinding");
  add_seed(node, A_SEED, "Seed");
  add_float(node,
            A_CONTROL_POINTS_DENSITY,
            "Control Points Density",
            0.01f,
            0.0001f,
            0.1f,
            "{:.4f}",
            true);
  add_float(node, A_ELEVATION_RATIO, "Elevation vs Slope Weight", 0.95f, 0.f, 0.99f);
  add_float(node, A_DISTANCE_EXPONENT, "Distance Exponent", 2.f, 0.1f, 4.f);
  add_float(node, A_UPWARD_PENALIZATION, "Upward Penalization", 0.1f, 0.f, 1.f);

  node.set_current_category("Riverbed Slope");
  add_float(node, A_RIVERBED_SLOPE, "Riverbed Slope", 0.1f, 0.f, 1.f);
  add_float(node, A_MINIMUM_DEPTH, "Minimum Depth", 1e-2f, 1e-4f, 1e-1f, "{:.2e}", true);

  node.set_current_category("Riverbank Carving");
  add_float(node, A_MERGING_RADIUS, "Merging Radius", 5e-2f, 1e-4f, 1e-1f, "{:.2e}", true);
  add_enum(node, A_RADIAL_PROFILE, "Radial Profile", enum_mappings.radial_profile_map, "Smoothstep Upper");
  add_float(node, A_RADIAL_PROFILE_PARAMETER, "Profile Sharpness", 2.f, 0.f, 8.f);
  // clang-format on

  setup_default_noise(node, {.noise_amp = 0.8f, .kw = 8.f, .smoothness = 0.f});
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_flow_fixing_mst_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  const auto *p_in      = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_noise_r = node.get_value_ref<hmap::VirtualArray>(P_NOISE_R);
  auto       *p_out     = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in)
    return;

  // --- Parameters

  // clang-format off
  const auto nx                   = float(p_in->shape.x);
  const auto seed                 = static_cast<std::uint32_t>(node.val<int>(A_SEED));
  const auto n_pixels = static_cast<size_t>(p_in->shape.x) *
                        static_cast<size_t>(p_in->shape.y);
  const auto control_points_density = node.val<float>(A_CONTROL_POINTS_DENSITY);
  const auto control_points_count   = std::max<size_t>(
      100,
      static_cast<size_t>(std::round(control_points_density * n_pixels)));
  const auto riverbed_talus      = node.val_talus(A_RIVERBED_SLOPE);
  const auto elevation_ratio     = node.val<float>(A_ELEVATION_RATIO);
  const auto distance_exponent   = node.val<float>(A_DISTANCE_EXPONENT);
  const auto upward_penalization = node.val<float>(A_UPWARD_PENALIZATION);
  const auto minimum_depth       = node.val<float>(A_MINIMUM_DEPTH);
  const auto merging_distance    = node.val<float>(A_MERGING_RADIUS) * nx;
  const auto radial_profile      = node.val_enum<hmap::RadialProfile>(A_RADIAL_PROFILE);
  const auto radial_profile_parameter = node.val<float>(A_RADIAL_PROFILE_PARAMETER);
  // clang-format on

  // --- Prepare default noise

  hmap::VirtualArray noise_default_r(CONFIG(node));
  std::uint32_t      seed_increment = 0;
  generate_noise(node, p_noise_r, noise_default_r, ++seed_increment);

  // --- Compute

  *p_out = hmap::va::flow_fixing_mst_triangulated(node.cfg().cm_cpu,
                                                  *p_in,
                                                  control_points_count,
                                                  seed,
                                                  riverbed_talus,
                                                  elevation_ratio,
                                                  distance_exponent,
                                                  upward_penalization,
                                                  minimum_depth,
                                                  merging_distance,
                                                  radial_profile,
                                                  radial_profile_parameter,
                                                  p_noise_r);

  // --- Post-process

  p_out->sync_overlap_buffers();
  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
