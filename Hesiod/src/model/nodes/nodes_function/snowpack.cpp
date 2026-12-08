/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <cfloat>
#include <cstdint>
#include <map>
#include <string>

#include "highmap/hydrology/hydrology.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION_IN  = "elevation_in";
constexpr const char *P_DEPTH_MAP     = "depth_map";
constexpr const char *P_MELTING_MAP   = "melting_map";
constexpr const char *P_ELEVATION_OUT = "elevation";
constexpr const char *P_SNOW_DEPTH    = "snow_depth";
constexpr const char *P_SNOW_MASK     = "snow_mask";
constexpr const char *P_TEXTURE       = "texture";

// Snowfall
constexpr const char *A_SNOW_DEPTH    = "snow_depth";
constexpr const char *A_DENSITY       = "density";
constexpr const char *A_ALTITUDE_GAIN = "altitude_gain";
constexpr const char *A_VARIABILITY   = "variability";
constexpr const char *A_SEED          = "seed";

// Slopes & avalanches
constexpr const char *A_RELATIVE_SLOPE = "relative_slope";
constexpr const char *A_ROCK_EXPOSURE  = "rock_exposure";
constexpr const char *A_REPOSE_SLOPE   = "repose_slope";
constexpr const char *A_STICKINESS     = "stickiness";
constexpr const char *A_RUNOUT         = "runout";
constexpr const char *A_SETTLING       = "settling";

// Wind
constexpr const char *A_WIND_STRENGTH = "wind_strength";
constexpr const char *A_WIND_ANGLE    = "wind_angle";
constexpr const char *A_DRIFT_LENGTH  = "drift_length";

// Melt
constexpr const char *A_MELT_STRENGTH  = "melt_strength";
constexpr const char *A_SNOWLINE       = "snowline";
constexpr const char *A_SNOWLINE_WIDTH = "snowline_width";
constexpr const char *A_SUN_STRENGTH   = "sun_strength";
constexpr const char *A_SUN_AZIMUTH    = "sun_azimuth";
constexpr const char *A_SUN_ZENITH     = "sun_zenith";

// Solver
constexpr const char *A_ITERATIONS         = "iterations";
constexpr const char *A_OUTFLOW_BOUNDARIES = "outflow_boundaries";

// Color view
constexpr const char *A_COLORING       = "coloring";
constexpr const char *A_SNOW_COLOR     = "snow_color";
constexpr const char *A_GROUND_COLOR   = "ground_color";
constexpr const char *A_COVERAGE_DEPTH = "coverage_depth";

namespace
{

const std::map<std::string, int> coloring_map = {
    {"Snow Cover", hmap::SnowpackColoring::SPC_COVER},
    {"Snow Depth", hmap::SnowpackColoring::SPC_DEPTH},
    {"Processes", hmap::SnowpackColoring::SPC_PROCESSES}};

} // namespace

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_snowpack_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // port(s)
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DEPTH_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MELTING_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_ELEVATION_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SNOW_DEPTH, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SNOW_MASK, CONFIG(node));
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_TEXTURE, CONFIG_TEX(node));

  // attribute(s)
  // clang-format off
  node.set_current_category("Snowfall");
  add_float(node, A_SNOW_DEPTH, "Snow Amount", 0.01f, 0.0005f, 0.2f, "{:.2e}", /* log */ true);
  add_float(node, A_DENSITY, "Snow Density", 0.5f, 0.f, 1.f);
  add_float(node, A_ALTITUDE_GAIN, "Altitude Gain", 0.4f, 0.f, 2.f);
  add_float(node, A_VARIABILITY, "Variability", 0.5f, 0.f, 1.f);
  add_seed(node, A_SEED, "Seed");

  node.set_current_category("Slopes & Avalanches");
  add_bool(node, A_RELATIVE_SLOPE, "Repose Slope From Terrain", true);
  add_float(node, A_ROCK_EXPOSURE, "Rock Exposure", 0.25f, 0.f, 0.9f);
  add_float(node, A_REPOSE_SLOPE, "Repose Slope", 1.5f, 0.05f, FLT_MAX);
  add_float(node, A_STICKINESS, "Stickiness", 0.5f, 0.f, 2.f);
  add_float(node, A_RUNOUT, "Avalanche Runout", 0.5f, 0.f, 1.f);
  add_float(node, A_SETTLING, "Settling", 0.5f, 0.f, 2.f);

  node.set_current_category("Wind");
  add_float(node, A_WIND_STRENGTH, "Wind Strength", 0.5f, 0.f, 2.f);
  add_angle(node, A_WIND_ANGLE, "Wind Direction", 30.f, -180.f, 180.f);
  add_float(node, A_DRIFT_LENGTH, "Drift Length", 0.06f, 0.005f, 0.3f, "{:.3f}");

  node.set_current_category("Melt");
  add_float(node, A_MELT_STRENGTH, "Melt Strength", 1.f, 0.f, 4.f);
  add_float(node, A_SNOWLINE, "Snowline", 0.25f, -0.5f, 1.5f);
  add_float(node, A_SNOWLINE_WIDTH, "Snowline Width", 0.25f, 0.01f, 1.f);
  add_float(node, A_SUN_STRENGTH, "Sun Influence", 0.5f, 0.f, 2.f);
  add_angle(node, A_SUN_AZIMUTH, "Sun Azimuth", 180.f, -180.f, 180.f);
  add_float(node, A_SUN_ZENITH, "Sun Zenith", 50.f, 0.f, 85.f, "{:.0f}°");

  node.set_current_category("Solver");
  add_int(node, A_ITERATIONS, "Iterations", 24, 4, 128);
  add_bool(node, A_OUTFLOW_BOUNDARIES, "Outflow Boundaries", true);

  node.set_current_category("Color View");
  add_enum(node, A_COLORING, "Coloring", coloring_map, "Snow Cover");
  add_color(node, A_SNOW_COLOR, "Snow Color", {0.95f, 0.96f, 0.98f, 1.f});
  add_color(node, A_GROUND_COLOR, "Ground Color", {0.36f, 0.33f, 0.30f, 1.f});
  add_float(node, A_COVERAGE_DEPTH, "Full Cover Depth", 0.1f, 0.01f, 1.f);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_snowpack_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  const auto *p_z = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION_IN);
  if (!p_z)
    return;

  const auto *p_depth_map   = node.get_value_ref<hmap::VirtualArray>(P_DEPTH_MAP);
  const auto *p_melting_map = node.get_value_ref<hmap::VirtualArray>(P_MELTING_MAP);

  auto *p_z_out = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION_OUT);
  auto *p_snow  = node.get_value_ref<hmap::VirtualArray>(P_SNOW_DEPTH);
  auto *p_mask  = node.get_value_ref<hmap::VirtualArray>(P_SNOW_MASK);
  auto *p_tex   = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);

  // --- Parameters

  hmap::SnowpackParams params;
  params.snow_depth    = node.val<float>(A_SNOW_DEPTH);
  params.density       = node.val<float>(A_DENSITY);
  params.altitude_gain = node.val<float>(A_ALTITUDE_GAIN);
  params.variability   = node.val<float>(A_VARIABILITY);
  params.seed          = static_cast<std::uint32_t>(node.val<int>(A_SEED));

  params.relative_slope = node.val<bool>(A_RELATIVE_SLOPE);
  params.rock_exposure  = node.val<float>(A_ROCK_EXPOSURE);
  params.repose_slope   = node.val<float>(A_REPOSE_SLOPE);
  params.stickiness     = node.val<float>(A_STICKINESS);
  params.runout         = node.val<float>(A_RUNOUT);
  params.settling       = node.val<float>(A_SETTLING);

  params.wind_strength = node.val<float>(A_WIND_STRENGTH);
  params.wind_angle    = node.val<float>(A_WIND_ANGLE);
  params.drift_length  = node.val<float>(A_DRIFT_LENGTH);

  params.melt_strength  = node.val<float>(A_MELT_STRENGTH);
  params.snowline       = node.val<float>(A_SNOWLINE);
  params.snowline_width = node.val<float>(A_SNOWLINE_WIDTH);
  params.sun_strength   = node.val<float>(A_SUN_STRENGTH);
  params.sun_azimuth    = node.val<float>(A_SUN_AZIMUTH);
  params.sun_zenith     = node.val<float>(A_SUN_ZENITH);

  params.iterations         = node.val<int>(A_ITERATIONS);
  params.outflow_boundaries = node.val<bool>(A_OUTFLOW_BOUNDARIES);
  params.coverage_depth     = node.val<float>(A_COVERAGE_DEPTH);

  const auto      coloring     = node.val_enum<hmap::SnowpackColoring>(A_COLORING);
  const glm::vec4 snow_color   = node.val<glm::vec4>(A_SNOW_COLOR);
  const glm::vec4 ground_color = node.val<glm::vec4>(A_GROUND_COLOR);

  // --- Compute

  // the snowpack is solved over the whole domain at once: snow travels from
  // the summits to the valley floors, which no tile can do on its own
  const hmap::ComputeMode &cm = node.cfg().cm_cpu;

  hmap::Array z = p_z->to_array(cm);
  hmap::Array depth_map;
  hmap::Array melting_map;

  if (p_depth_map)
    depth_map = p_depth_map->to_array(cm);

  if (p_melting_map)
    melting_map = p_melting_map->to_array(cm);

  // the process view needs the depth moved by each process
  const bool processes = coloring == hmap::SnowpackColoring::SPC_PROCESSES;

  hmap::Array coverage;
  hmap::Array wind;
  hmap::Array avalanche;
  hmap::Array melt;
  float       repose_slope = 0.f;

  const hmap::Array snow = hmap::snowpack(z,
                                          params,
                                          p_depth_map ? &depth_map : nullptr,
                                          p_melting_map ? &melting_map : nullptr,
                                          &coverage,
                                          processes ? &wind : nullptr,
                                          processes ? &avalanche : nullptr,
                                          processes ? &melt : nullptr,
                                          &repose_slope);

  if (snow.shape != z.shape)
    return;

  const hmap::Texture tex = hmap::snowpack_colorize(
      z,
      snow,
      coverage,
      params.snow_depth,
      repose_slope,
      coloring,
      processes ? &wind : nullptr,
      processes ? &avalanche : nullptr,
      processes ? &melt : nullptr,
      {snow_color.r, snow_color.g, snow_color.b},
      {ground_color.r, ground_color.g, ground_color.b});

  // --- Outputs

  p_snow->from_array(snow, cm);
  p_mask->from_array(coverage, cm);

  if (tex.num_channels() == 4)
    p_tex->from_arrays(
        {&tex.channels[0], &tex.channels[1], &tex.channels[2], &tex.channels[3]},
        cm);

  z += snow;
  p_z_out->from_array(z, cm);
}

} // namespace hesiod
