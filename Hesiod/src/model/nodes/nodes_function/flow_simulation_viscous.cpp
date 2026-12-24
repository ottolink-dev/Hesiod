/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/hydrology/hydrology.hpp"
#include "highmap/primitives.hpp"
#include "highmap/range.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION     = "elevation_in";
constexpr const char *P_DEPTH_MAP     = "depth_map";
constexpr const char *P_DEPTH_IN      = "depth_in";
constexpr const char *P_ELEVATION_OUT = "elevation";
constexpr const char *P_DEPTH_OUT     = "depth";

constexpr const char *A_INITIAL_DEPTH       = "initial_depth";
constexpr const char *A_DURATION            = "simulation_duration";
constexpr const char *A_POWER               = "flow_power";
constexpr const char *A_OUTFLOW_BOUNDARIES  = "outflow_boundaries";
constexpr const char *A_CUTOFF_RESOLUTION   = "cutoff_resolution";
constexpr const char *A_YIELD_STRESS        = "yield_stress";
constexpr const char *A_FRICTION_SLOPE      = "friction_slope";
constexpr const char *A_SOLIDIFICATION_RATE = "solidification_rate";
constexpr const char *A_INFLOW_RATIO        = "inflow_ratio";
constexpr const char *A_DMAP_TYPE           = "depth_map_type";
constexpr const char *A_POST_FILTER         = "post_filter";
constexpr const char *A_FILTER_RADIUS       = "filter_radius";
constexpr const char *A_SHIFT_TO_ZERO       = "shift_to_zero";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_flow_simulation_viscous_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // port(s)
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DEPTH_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DEPTH_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_ELEVATION_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_DEPTH_OUT, CONFIG(node));

  // attribute(s)
  // clang-format off
  node.set_current_category("Depth Setup");
  add_float(node, A_INITIAL_DEPTH, "Initial Material Depth", 0.1f, 0.01f, 0.5f, "{:.2e}", /* log */ true);
  add_enum(node, A_DMAP_TYPE, "Predefined Depth Map", DefaultMapOptions::type_map());

  node.set_current_category("Solver");
  add_float(node, A_DURATION, "Simulation Duration", 1.f, 0.f, FLT_MAX);
  add_float(node, A_POWER, "Flow Power", 2.5f, 1.f, 4.f);
  add_bool(node, A_OUTFLOW_BOUNDARIES, "Outflow Boundaries", false);
  add_int(node, A_CUTOFF_RESOLUTION, "Multiscale Cutoff Resolution", 512, 64, 2048);

  node.set_current_category("Rheology");
  add_float(node, A_YIELD_STRESS, "Yield Stress", 0.f, 0.f, 0.01f);
  add_float(node, A_FRICTION_SLOPE, "Friction Slope", 0.f, 0.f, 2.f);
  add_float(node, A_SOLIDIFICATION_RATE, "Solidification Rate", 0.f, 0.f, 0.01f);
  add_float(node, A_INFLOW_RATIO, "Inflow Ratio", 0.f, 0.f, 1.f);

  node.set_current_category("Post-Filter");
  add_bool(node, A_POST_FILTER, "Enable Post Filtering", true);
  add_float(node, A_FILTER_RADIUS, "Filter Radius", 0.05f, 0.f, 0.2f);
  add_bool(node, A_SHIFT_TO_ZERO, "Rebase Depth to Zero", true);
  // clang-format on

  set_enabled_by(node, A_POST_FILTER, {A_FILTER_RADIUS});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_flow_simulation_viscous_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  auto *p_z = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);

  if (!p_z)
    return;

  auto *p_depth_map = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_MAP);
  auto *p_depth_in  = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_IN);
  auto *p_z_out     = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION_OUT);
  auto *p_depth_out = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_OUT);

  // --- Params

  // clang-format off
  const auto initial_depth       = node.val<float>(A_INITIAL_DEPTH);
  const auto duration            = node.val<float>(A_DURATION);
  const auto power               = node.val<float>(A_POWER);
  const auto outflow_boundaries  = node.val<bool>(A_OUTFLOW_BOUNDARIES);
  const auto cutoff_resolution   = node.val<int>(A_CUTOFF_RESOLUTION);
  const auto yield_stress        = node.val<float>(A_YIELD_STRESS);
  const auto friction_slope      = node.val<float>(A_FRICTION_SLOPE);
  const auto solidification_rate = node.val<float>(A_SOLIDIFICATION_RATE);
  const auto inflow_ratio        = node.val<float>(A_INFLOW_RATIO);
  const auto dmap_type           = node.val_enum<DefaultMapOptions::Type>(A_DMAP_TYPE);
  const auto post_filter         = node.val<bool>(A_POST_FILTER);
  const auto filter_radius       = node.val<float>(A_FILTER_RADIUS);
  const auto shift_to_zero       = node.val<bool>(A_SHIFT_TO_ZERO);
  // clang-format on

  // --- Compute mode

  const int nx         = p_depth_out->shape.x;
  const int iterations = int(duration * nx);

  // --- Resolve depth map source

  // may be overriden when the depth is set as an input
  float mat_depth_updated = initial_depth;

  hmap::VirtualArray dmap(CONFIG(node));

  if (p_depth_in)
  {
    copy_data(*p_depth_in, dmap, node.cfg().cm_cpu);
    mat_depth_updated = dmap.max(node.cfg().cm_cpu);
    p_depth_map       = &dmap;
  }
  else if (!p_depth_map)
  {
    auto map_type = dmap_type;
    auto options  = DefaultMapOptions{.map_type = map_type};

    generate_map(node, p_depth_map, dmap, options);
  }
  else
  {
    copy_data(*p_depth_map, dmap, node.cfg().cm_cpu);
    p_depth_map = &dmap;
  }

  // --- Simulation

  // retrieve depth range for normalization
  float dmin = p_depth_map->min(node.cfg().cm_cpu);
  float dmax = p_depth_map->max(node.cfg().cm_cpu);

  if (dmin != dmax)
    dmap.remap(0.f, 1.f, node.cfg().cm_cpu);

  // compute using HighMap's multiscale viscoplastic solver
  *p_depth_out = hmap::va::flow_simulation_viscous(node.cfg().cm_gpu,
                                                   *p_z,
                                                   mat_depth_updated,
                                                   dmap,
                                                   iterations,
                                                   cutoff_resolution,
                                                   /* dt */ -1.f,
                                                   /* dry_out_ratio */ 0.f,
                                                   /* viscosity */ 1.f,
                                                   power,
                                                   /* evap_rate */ 0.f,
                                                   outflow_boundaries,
                                                   yield_stress,
                                                   friction_slope,
                                                   solidification_rate,
                                                   inflow_ratio);

  hmap::for_each_tile(
      {p_z, p_depth_out},
      {p_z_out},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_z, pa_depth_out] = unpack<2>(p_arrays_in);
        auto [pa_z_out]           = unpack<1>(p_arrays_out);

        *pa_z_out = *pa_z + *pa_depth_out;
      },
      node.cfg().cm_cpu);

  // --- clean-up output

  // post-filter
  if (post_filter)
  {
    const int ir = std::max(1, int(filter_radius * nx));

    hmap::for_each_tile(
        {p_z},
        {p_depth_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile &)
        {
          auto [pa_z]         = unpack<1>(p_arrays_in);
          auto [pa_depth_out] = unpack<1>(p_arrays_out);
          hmap::gpu::water_depth_filter(*pa_depth_out, *pa_z, ir);
        },
        node.cfg().cm_gpu);
  }

  // force minimum depth to be actually "zero" (more convenient)
  if (shift_to_zero)
    p_depth_out->remap(0.f, p_depth_out->max(node.cfg().cm_cpu), node.cfg().cm_cpu);
}

} // namespace hesiod
