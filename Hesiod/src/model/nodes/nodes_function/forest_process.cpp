/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/gradient.hpp"
#include "highmap/range.hpp"
#include "highmap/scatter/scatter_field.hpp"
#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/world/flora/forest.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_INPUT        = "input";
constexpr const char *P_OUTPUT       = "output";
constexpr const char *P_ELEVATION    = "elevation";
constexpr const char *P_DENSITY_MASK = "density_mask";
constexpr const char *P_DENSITY      = "density";

constexpr const char *A_SCALE_RADIUS                   = "scale_radius";
constexpr const char *A_PRUNE_COLLISIONS               = "prune_collisions";
constexpr const char *A_PRUNE_DENSITY                  = "prune_density";
constexpr const char *A_ENABLE_ELEVATION_SLOPE_PRUNING = "enable_elevation_slope_pruning";
constexpr const char *A_ELEVATION_RANGE                = "elevation_range";
constexpr const char *A_SLOPE_CUTOFF                   = "slope_cutoff";
constexpr const char *A_REINFORCE_CLASS_CLUSTERS       = "reinforce_class_clusters";
constexpr const char *A_COMPUTE_DENSITY                = "compute_density";
constexpr const char *A_SEED                           = "seed";

void setup_forest_process_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::Forest>(gnode::PortType::IN, P_INPUT);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DENSITY_MASK);
  node.add_port<hmap::Forest>(gnode::PortType::OUT, P_OUTPUT);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_DENSITY, CONFIG(node));

  // --- Attributes

  node.set_current_category("Transform & Clustering");
  add_float(node, A_SCALE_RADIUS, "Scale Radius", 1.0f, 0.0001f, 100.0f, "{:.2e}", true);
  add_bool(node, A_PRUNE_COLLISIONS, "Prune Collisions", false);
  add_int(node, A_REINFORCE_CLASS_CLUSTERS, "Reinforce Class Clusters", 0, 0, 16);

  node.set_current_category("Density Pruning");
  add_float(node, A_PRUNE_DENSITY, "Prune Density", 1.0f, 0.0f, 1.0f);
  add_bool(node,
           A_ENABLE_ELEVATION_SLOPE_PRUNING,
           "Enable Elevation / Slope Pruning",
           false);
  add_range(node, A_ELEVATION_RANGE, "Elevation Range", {0.f, 1.f}, -1.f, 2.f);
  add_float(node, A_SLOPE_CUTOFF, "Slope Cut-off", 1.0f, 0.0f, 1.0f);

  set_enabled_by(node,
                 A_ENABLE_ELEVATION_SLOPE_PRUNING,
                 {A_ELEVATION_RANGE, A_SLOPE_CUTOFF});

  node.set_current_category("Output & Seed");
  add_bool(node, A_COMPUTE_DENSITY, "Compute Density", false);
  add_seed(node, A_SEED, "Seed");
}

void compute_forest_process_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  auto *p_in_forest    = node.get_value_ref<hmap::Forest>(P_INPUT);
  auto *p_out_forest   = node.get_value_ref<hmap::Forest>(P_OUTPUT);
  auto *p_elevation    = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);
  auto *p_density_mask = node.get_value_ref<hmap::VirtualArray>(P_DENSITY_MASK);
  auto *p_out_density  = node.get_value_ref<hmap::VirtualArray>(P_DENSITY);

  if (!p_in_forest || p_in_forest->empty())
  {
    p_out_density->fill(0.0f, node.cfg().cm_cpu);
    return;
  }

  *p_out_forest = *p_in_forest;

  // --- Params

  const auto scale_radius                   = node.val<float>(A_SCALE_RADIUS);
  const auto prune_collisions               = node.val<bool>(A_PRUNE_COLLISIONS);
  const auto prune_density_ratio            = node.val<float>(A_PRUNE_DENSITY);
  const auto enable_elevation_slope_pruning = node.val<bool>(
      A_ENABLE_ELEVATION_SLOPE_PRUNING);
  const auto elevation_range          = node.val<glm::vec2>(A_ELEVATION_RANGE);
  const auto slope_cutoff             = node.val<float>(A_SLOPE_CUTOFF);
  const auto reinforce_class_clusters = node.val<int>(A_REINFORCE_CLASS_CLUSTERS);
  const auto compute_density          = node.val<bool>(A_COMPUTE_DENSITY);
  const auto base_seed                = static_cast<uint32_t>(node.val<int>(A_SEED));

  // --- Set elevation from heightmap & sharp elevation/slope pruning (optional input)

  if (p_elevation)
  {
    auto cm = node.cfg().cm_cpu;
    cm.mode = hmap::ForEachMode::VA_SEQUENTIAL;

    hmap::for_each_tile(
        {p_elevation},
        {},
        [&](const std::vector<const hmap::Array *> &p_arrays_in,
            std::vector<hmap::Array *> &,
            const hmap::UvTile  &region,
            hmap::ICommunicator &comm)
        {
          const auto [p_elev_tile] = unpack<1>(p_arrays_in);
          p_out_forest->set_elevation_from_terrain(*p_elev_tile, region.uv_rect);

          if (enable_elevation_slope_pruning)
          {
            p_out_forest->prune_by_field_value(*p_elev_tile,
                                               elevation_range,
                                               region.core_uv_rect());

            hmap::Array slope = hmap::gradient_norm(*p_elev_tile);
            hmap::normalize_and_clip(slope, 2.5f, true, true, comm);
            p_out_forest->prune_by_field_value(slope,
                                               {0.0f, slope_cutoff},
                                               region.core_uv_rect());
          }
        },
        cm);
  }

  // --- Scale radius (default 1.0, nothing)

  if (std::abs(scale_radius - 1.0f) > 1e-6f)
  {
    for (auto &item : *p_out_forest)
      item.radius *= scale_radius;
  }

  // --- Prune density

  if (prune_density_ratio == 0.f)
  {
    *p_out_forest = hmap::Forest{};
  }
  else if ((prune_density_ratio < 1.0f || p_density_mask) && !p_out_forest->empty())
  {
    hmap::VirtualArray  dummy_mask;
    hmap::VirtualArray *p_mask_va = p_density_mask ? p_density_mask : &dummy_mask;

    if (!p_density_mask)
    {
      dummy_mask = hmap::VirtualArray(CONFIG(node));
      dummy_mask.fill(1.0f, node.cfg().cm_cpu);
    }

    // sequential is mandatory to avoid race condition
    auto cm = node.cfg().cm_cpu;
    cm.mode = hmap::ForEachMode::VA_SEQUENTIAL;

    hmap::for_each_tile(
        {p_mask_va},
        {},
        [&](const std::vector<const hmap::Array *> &p_arrays_in,
            std::vector<hmap::Array *> &,
            const hmap::UvTile &region)
        {
          const auto [pa_mask]     = unpack<1>(p_arrays_in);
          const uint32_t tile_seed = base_seed + region.key.hash();

          p_out_forest->prune_density(*pa_mask,
                                      prune_density_ratio,
                                      tile_seed,
                                      region.core_uv_rect());
        },
        cm);
  }

  // --- Prune collisions (outside tile loop)

  if (prune_collisions && !p_out_forest->empty())
  {
    p_out_forest->prune_collisions();
  }

  // --- Reinforce class clusters

  if (reinforce_class_clusters > 0 && !p_out_forest->empty())
  {
    p_out_forest->reinforce_class_clusters(static_cast<size_t>(reinforce_class_clusters));
  }

  // --- Density estimator

  if (compute_density && !p_out_forest->empty())
  {
    hmap::for_each_tile(
        *p_out_density,
        [&](hmap::Array &density, const hmap::UvTile &region, hmap::ICommunicator &comm)
        {
          density = p_out_forest->to_density_map(density.shape,
                                                 0.0f,
                                                 std::nullopt,
                                                 false,
                                                 region,
                                                 comm);
        },
        node.cfg().cm_cpu);
  }
  else
  {
    p_out_density->fill(0.0f, node.cfg().cm_cpu);
  }
}

} // namespace hesiod
