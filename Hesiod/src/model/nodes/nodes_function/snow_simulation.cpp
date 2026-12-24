/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <map>
#include <string>
#include <vector>

#include "highmap/hydrology/hydrology.hpp"
#include "highmap/range.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION_IN   = "elevation_in";
constexpr const char *P_DEPTH_MAP      = "depth_map";
constexpr const char *P_SNOW_DEPTH_IN  = "snow_depth_in";
constexpr const char *P_MELTING_MAP    = "melting_map";
constexpr const char *P_ELEVATION_OUT  = "elevation";
constexpr const char *P_SNOW_DEPTH_OUT = "snow_depth";
constexpr const char *P_TEXTURE        = "texture";

constexpr const char *A_SNOW_DEPTH          = "snow_depth";
constexpr const char *A_TALUS_GLOBAL        = "talus_global";
constexpr const char *A_DURATION            = "duration";
constexpr const char *A_OUTFLOW_BOUNDARIES  = "outflow_boundaries";
constexpr const char *A_DMAP_TYPE           = "depth_map_type";
constexpr const char *A_POST_FILTER         = "post_filter";
constexpr const char *A_THERMAL_TALUS_RATIO = "thermal_talus_ratio";
constexpr const char *A_K_SNOW              = "k_snow";
constexpr const char *A_K_VISC              = "k_visc";
constexpr const char *A_K_CREEP             = "k_creep";
constexpr const char *A_K_MELT_FACTOR       = "k_melt_factor";
constexpr const char *A_K_DEPTH_RATIO       = "k_depth_ratio";
constexpr const char *A_K_DEPTH_SLOPE_RATIO = "k_depth_slope_ratio";
constexpr const char *A_CLAMP_MIN_RATIO     = "clamp_min_ratio";
constexpr const char *A_SHIFT_TO_ZERO       = "shift_to_zero";
constexpr const char *A_MELT_RANGE          = "melt_range";
constexpr const char *A_ELEVATION_EXP       = "elevation_exp";
constexpr const char *A_ELEVATION_STRENGTH  = "elevation_strength";
constexpr const char *A_SUN_AZIMUTH         = "sun_azimuth";
constexpr const char *A_SUN_ZENITH          = "sun_zenith";
constexpr const char *A_ASPECT_STRENGTH     = "aspect_strength";
constexpr const char *A_SLOPE_EXP           = "slope_exp";
constexpr const char *A_SLOPE_STRENGTH      = "slope_strength";

// Color view
constexpr const char *A_COLORING           = "coloring";
constexpr const char *A_SNOW_COLOR         = "snow_color";
constexpr const char *A_GROUND_COLOR       = "ground_color";
constexpr const char *A_COVERAGE_DEPTH     = "coverage_depth";
constexpr const char *A_TRANSPARENT_GROUND = "transparent_ground";

namespace
{

const std::map<std::string, int> coloring_map = {
    {"Snow Cover", hmap::SnowpackColoring::SPC_COVER},
    {"Snow Depth", hmap::SnowpackColoring::SPC_DEPTH}};

} // namespace

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_snow_simulation_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // port(s)
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DEPTH_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_SNOW_DEPTH_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MELTING_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_ELEVATION_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SNOW_DEPTH_OUT, CONFIG(node));
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_TEXTURE, CONFIG_TEX(node));

  // attribute(s)
  // clang-format off
  node.set_current_category("Snow Setup");
  add_float(node, A_SNOW_DEPTH, "Snow Amount", 0.02f, 0.001f, 0.5f, "{:.2e}", /* log */ true);
  add_enum(node, A_DMAP_TYPE, "Predefined Depth Map", DefaultMapOptions::type_map(), "Uniform");

  node.set_current_category("Solver");
  add_float(node, A_DURATION, "Simulation Duration", 2.f, 0.f, FLT_MAX);
  add_bool(node, A_OUTFLOW_BOUNDARIES, "Outflow Boundaries", false);

  node.set_current_category("Physics");
  add_float(node, A_TALUS_GLOBAL, "Base Repose Slope", 1.5f, 0.f, FLT_MAX);
  add_float(node, A_K_SNOW, "Avalanche Strength", 0.5f, 0.f, 1.f);
  add_float(node, A_K_VISC, "Viscosity Strength", 0.2f, 0.f, 0.5f);
  add_float(node, A_K_CREEP, "Creep Strength", 0.1f, 0.f, 0.5f);
  add_float(node, A_K_DEPTH_RATIO, "Depth Stiffening", 0.8f, 0.f, 1.5f);
  add_float(node, A_K_DEPTH_SLOPE_RATIO, "Depth Repose Boost", 1.5f, 0.f, 4.f);
  add_float(node, A_THERMAL_TALUS_RATIO, "Thermal Repose Ratio", 0.8f, 0.01f, 1.f);

  node.set_current_category("Melting");
  add_float(node, A_K_MELT_FACTOR, "Melting Strength", 0.8f, 0.f, 1.f);
  add_range(node, A_MELT_RANGE, "Melt Elevation Range", glm::vec2(0.f, 0.3f), -1.f, 2.f);
  add_float(node, A_ELEVATION_EXP, "Elevation Exponent", 1.f, 0.01f, 4.f);
  add_float(node, A_ELEVATION_STRENGTH, "Elevation Strength", 1.f, 0.f, 1.f);
  add_float(node, A_SUN_AZIMUTH, "Sun Azimuth", 0.f, -180.f, 180.f, "{:.0f}°");
  add_float(node, A_SUN_ZENITH, "Sun Zenith", 60.f, 0.f, 90.f, "{:.0f}°");
  add_float(node, A_ASPECT_STRENGTH, "Aspect Strength", 0.f, 0.f, 1.f);
  add_float(node, A_SLOPE_EXP, "Slope Exponent", 1.f, 0.01f, 4.f);
  add_float(node, A_SLOPE_STRENGTH, "Slope Strength", 0.f, 0.f, 1.f);

  node.set_current_category("Post-Filter");
  add_bool(node, A_POST_FILTER, "Enable Thermal Relaxation", false);
  add_float(node, A_CLAMP_MIN_RATIO, "Lower Threshold Ratio", 0.f, 0.f, 0.5f, "{:.2f}");
  add_bool(node, A_SHIFT_TO_ZERO, "Rebase Snow to Zero", true);

  set_enabled_by(node, A_POST_FILTER, {A_CLAMP_MIN_RATIO});

  node.set_current_category("Color View");
  add_enum(node, A_COLORING, "Coloring", coloring_map, "Snow Cover");
  add_color(node, A_SNOW_COLOR, "Snow Color", {0.95f, 0.96f, 0.98f, 1.f});
  add_color(node, A_GROUND_COLOR, "Ground Color", {0.36f, 0.33f, 0.30f, 1.f});
  add_float(node, A_COVERAGE_DEPTH, "Full Cover Depth", 0.002f, 0.0001f, 0.2f, "{:.2e}", /* log */ true);
  add_bool(node, A_TRANSPARENT_GROUND, "Transparent Ground", false);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_snow_simulation_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  auto *p_z = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION_IN);
  if (!p_z)
    return;

  auto *p_depth_map     = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_MAP);
  auto *p_snow_depth_in = node.get_value_ref<hmap::VirtualArray>(P_SNOW_DEPTH_IN);
  auto *p_snow_depth    = node.get_value_ref<hmap::VirtualArray>(P_SNOW_DEPTH_OUT);
  auto *p_melting_map   = node.get_value_ref<hmap::VirtualArray>(P_MELTING_MAP);
  auto *p_z_out         = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION_OUT);
  auto *p_tex           = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);

  // --- Params

  // clang-format off
  const auto snow_depth          = node.val<float>(A_SNOW_DEPTH);
  const auto duration           = node.val<float>(A_DURATION);
  const auto outflow_boundaries = node.val<bool>(A_OUTFLOW_BOUNDARIES);
  const auto dmap_type          = node.val_enum<DefaultMapOptions::Type>(A_DMAP_TYPE);
  const auto post_filter        = node.val<bool>(A_POST_FILTER);
  const auto thermal_talus_ratio = node.val<float>(A_THERMAL_TALUS_RATIO);
  const auto k_snow             = node.val<float>(A_K_SNOW);
  const auto k_visc             = node.val<float>(A_K_VISC);
  const auto k_creep            = node.val<float>(A_K_CREEP);
  const auto k_melt_factor      = node.val<float>(A_K_MELT_FACTOR);
  const auto k_depth_ratio      = node.val<float>(A_K_DEPTH_RATIO);
  const auto k_depth_slope_ratio= node.val<float>(A_K_DEPTH_SLOPE_RATIO);
  const auto clamp_min_ratio    = node.val<float>(A_CLAMP_MIN_RATIO);
  const auto shift_to_zero      = node.val<bool>(A_SHIFT_TO_ZERO);
  const auto melt_range         = node.val<glm::vec2>(A_MELT_RANGE);
  const auto elevation_exp      = node.val<float>(A_ELEVATION_EXP);
  const auto elevation_strength = node.val<float>(A_ELEVATION_STRENGTH);
  const auto sun_azimuth        = node.val<float>(A_SUN_AZIMUTH);
  const auto sun_zenith         = node.val<float>(A_SUN_ZENITH);
  const auto aspect_strength    = node.val<float>(A_ASPECT_STRENGTH);
  const auto slope_exp          = node.val<float>(A_SLOPE_EXP);
  const auto slope_strength     = node.val<float>(A_SLOPE_STRENGTH);
  const auto coverage_depth     = node.val<float>(A_COVERAGE_DEPTH);
  // clang-format on

  const auto      coloring           = node.val_enum<hmap::SnowpackColoring>(A_COLORING);
  const glm::vec4 snow_color         = node.val<glm::vec4>(A_SNOW_COLOR);
  const glm::vec4 ground_color       = node.val<glm::vec4>(A_GROUND_COLOR);
  const bool      transparent_ground = node.val<bool>(A_TRANSPARENT_GROUND);

  // --- Compute mode

  const int   nx         = p_z->shape.x;
  const int   iterations = int(duration * nx);
  const float talus      = node.val_talus(A_TALUS_GLOBAL);

  // buffers sync when multithreading (heuristic)
  const int sync_interval = std::max(30, (node.cfg().halo * 3) / 4);

  // --- Create talus virtual array

  hmap::VirtualArray talus_map = hmap::VirtualArray(CONFIG(node));
  talus_map.fill(talus, node.cfg().cm_cpu);

  // --- Create melting map if not available

  hmap::VirtualArray melting_map = hmap::VirtualArray(CONFIG(node));

  if (!p_melting_map)
  {
    p_melting_map = &melting_map;

    hmap::for_each_tile(
        {p_z},
        {p_melting_map},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile &)
        {
          const auto [pa_z]     = unpack<1>(p_arrays_in);
          auto [pa_melting_map] = unpack<1>(p_arrays_out);

          *pa_melting_map = hmap::snow_melting_map(*pa_z,
                                                   melt_range.x,
                                                   melt_range.y,
                                                   elevation_exp,
                                                   elevation_strength,
                                                   sun_azimuth,
                                                   sun_zenith,
                                                   aspect_strength,
                                                   slope_exp,
                                                   slope_strength);
        },
        node.cfg().cm_cpu);
  }

  // --- Resolve depth map source

  // may be overriden when the snow depth is set as an input
  float snow_depth_updated = snow_depth;

  hmap::VirtualArray dmap(CONFIG(node));

  // provided input snow depth has priority, if not use the a
  // uniform depth map if the depth map input is not set
  if (p_snow_depth_in)
  {
    copy_data(*p_snow_depth_in, dmap, node.cfg().cm_cpu);
    snow_depth_updated = dmap.max(node.cfg().cm_cpu);
    p_depth_map        = &dmap;
  }
  else if (!p_depth_map)
  {
    auto map_type = dmap_type;
    auto options  = DefaultMapOptions{.map_type = map_type};

    generate_map(node, p_depth_map, dmap, options);
  }

  // --- Snow simulation

  // retrieve depth range for normalization
  float dmin = p_depth_map->min(node.cfg().cm_cpu);
  float dmax = p_depth_map->max(node.cfg().cm_cpu);

  if (dmin == dmax)
  {
    dmin = 0.f;
    dmax = 1.f;
  }

  // compute
  std::vector<hmap::VirtualArray *> outputs = p_tex->channels_ptr();
  outputs.insert(outputs.begin(), p_snow_depth);
  outputs.insert(outputs.begin(), p_z_out);

  hmap::for_each_tile(
      {p_z, p_depth_map, p_melting_map, &talus_map},
      outputs,
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_z, pa_depth_map, pa_melting_map, pa_talus_map] = unpack<4>(p_arrays_in);
        hmap::Array *pa_z_out                                   = p_arrays_out[0];
        hmap::Array *pa_snow_depth                              = p_arrays_out[1];

        hmap::Array depth_map_scaled = *pa_depth_map;
        hmap::remap(depth_map_scaled, 0.f, 1.f, dmin, dmax);

        *pa_snow_depth = hmap::gpu::snow_simulation(*pa_z,
                                                    snow_depth_updated,
                                                    *pa_depth_map,
                                                    *pa_melting_map,
                                                    *pa_talus_map,
                                                    iterations,
                                                    /* dt */ 0.5f,
                                                    /* fall_iterations_ratio */ 1.f,
                                                    k_snow,
                                                    k_visc,
                                                    k_melt_factor,
                                                    k_depth_ratio,
                                                    k_depth_slope_ratio,
                                                    k_creep,
                                                    post_filter,
                                                    thermal_talus_ratio,
                                                    outflow_boundaries,
                                                    clamp_min_ratio * snow_depth_updated,
                                                    shift_to_zero,
                                                    sync_interval,
                                                    region,
                                                    comm);

        *pa_z_out = *pa_z + *pa_snow_depth;

        hmap::Array coverage = *pa_snow_depth / std::max(coverage_depth, 1e-6f);
        hmap::clamp(coverage, 0.f, 1.f);

        hmap::Texture tex = hmap::snow_colorize(
            *pa_z,
            *pa_snow_depth,
            coverage,
            snow_depth_updated,
            talus,
            coloring,
            nullptr,
            nullptr,
            nullptr,
            {snow_color.r, snow_color.g, snow_color.b},
            {ground_color.r, ground_color.g, ground_color.b},
            region,
            transparent_ground);

        for (size_t ch = 2; ch < p_arrays_out.size(); ++ch)
          *p_arrays_out[ch] = std::move(tex.channels[ch - 2]);
      },
      node.cfg().cm_gpu);

  p_tex->sync_overlap_buffers();
}

} // namespace hesiod
