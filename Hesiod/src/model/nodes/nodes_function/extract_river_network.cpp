/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/carving.hpp"
#include "highmap/geometry/graph.hpp"
#include "highmap/hydrology/river_network.hpp"
#include "highmap/math.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN          = "input";
constexpr const char *P_SOURCES     = "sources";
constexpr const char *P_RAIN        = "rain";
constexpr const char *P_OUT         = "output";
constexpr const char *P_WATER_DEPTH = "water_depth";

// Hydrology & outlets
constexpr const char *A_SEED                = "seed";
constexpr const char *A_USE_SEA_LEVEL       = "use_sea_level";
constexpr const char *A_SEA_LEVEL           = "sea_level";
constexpr const char *A_SEED_BORDERS        = "seed_borders";
constexpr const char *A_STOCHASTIC_EXPONENT = "stochastic_exponent";
constexpr const char *A_LAKE_HANDLING       = "lake_handling";

// Channel extraction
constexpr const char *A_AUTO_EXTRACT       = "auto_extract";
constexpr const char *A_AREA_THRESHOLD     = "area_threshold";
constexpr const char *A_SLOPE_EXPONENT     = "slope_exponent";
constexpr const char *A_MIN_STRAHLER_ORDER = "min_strahler_order";
constexpr const char *A_MIN_REACH_LENGTH   = "min_reach_length";
constexpr const char *A_MAX_BASINS         = "max_basins";
constexpr const char *A_SOURCE_SNAP_RADIUS = "source_snap_radius";

// Geometry refinement
constexpr const char *A_SIMPLIFY_TOLERANCE = "simplify_tolerance";
constexpr const char *A_SMOOTH_ITERATIONS  = "smooth_iterations";
constexpr const char *A_SMOOTH_STRENGTH    = "smooth_strength";

// Graph modifiers
constexpr const char *A_ENABLE_DECIMATE        = "enable_decimate";
constexpr const char *A_DECIMATE_SAMPLING      = "decimate_sampling";
constexpr const char *A_FRACTALIZE             = "fractalize";
constexpr const char *A_FRACTALIZE_ITERATIONS  = "fractalize_iterations";
constexpr const char *A_FRACTALIZE_SIGMA       = "fractalize_sigma";
constexpr const char *A_FRACTALIZE_PERSISTENCE = "fractalize_persistence";
constexpr const char *A_MEANDERIZE             = "meanderize";
constexpr const char *A_MEANDER_RATIO          = "meander_ratio";
constexpr const char *A_MEANDER_NOISE_RATIO    = "meander_noise_ratio";
constexpr const char *A_MEANDER_ITERATIONS     = "meander_iterations";
constexpr const char *A_MEANDER_EDGE_DIVISIONS = "meander_edge_divisions";
constexpr const char *A_ENFORCE_DOWNHILL_SLOPE = "enforce_downhill_slope";

// Carving
constexpr const char *A_CARVE_RIVER     = "carve_river";
constexpr const char *A_WIDTH           = "width";
constexpr const char *A_HEADWATER_WIDTH = "headwater_width";
constexpr const char *A_WIDTH_EXPONENT  = "width_exponent";
constexpr const char *A_DEPTH           = "depth";
constexpr const char *A_DEPTH_EXPONENT  = "depth_exponent";
constexpr const char *A_SLOPE           = "slope";
constexpr const char *A_SHOULDER_HEIGHT = "shoulder_height";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_extract_river_network_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::Cloud>(gnode::PortType::IN, P_SOURCES);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_RAIN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_WATER_DEPTH, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Hydrology");
  add_seed(node, A_SEED, "Seed");
  add_bool(node, A_USE_SEA_LEVEL, "Use Sea Level", false);
  add_float(node, A_SEA_LEVEL, "Sea Level", 0.f, -1.f, 1.f);
  add_bool(node, A_SEED_BORDERS, "Seed Borders", true);
  add_float(node, A_STOCHASTIC_EXPONENT, "Stochastic Exponent", 1.f, 0.f, 4.f);
  add_enum(node, A_LAKE_HANDLING, "Lake Handling", enum_mappings.lake_handling_map, "Breach Through");

  node.set_current_category("Channel Extraction");
  add_bool(node, A_AUTO_EXTRACT, "Auto Extract", true);
  add_float(node, A_AREA_THRESHOLD, "Area Threshold", 0.005f, 0.0001f, 0.1f, "{:.4f}", true);
  add_float(node, A_SLOPE_EXPONENT, "Slope Exponent", 0.f, 0.f, 2.f);
  add_int(node, A_MIN_STRAHLER_ORDER, "Min Strahler Order", 1, 1, 6);
  add_float(node, A_MIN_REACH_LENGTH, "Min Reach Length", 0.01f, 0.f, 0.2f);
  add_int(node, A_MAX_BASINS, "Max Basins", 0, 0, 32);
  add_float(node, A_SOURCE_SNAP_RADIUS, "Source Snap Radius", 0.02f, 0.f, 0.1f);

  node.set_current_category("Geometry Refinement");
  add_float(node, A_SIMPLIFY_TOLERANCE, "Simplify Tolerance", 0.f, 0.f, 0.02f, "{:.3f}");
  add_int(node, A_SMOOTH_ITERATIONS, "Smooth Iterations", 3, 0, 10);
  add_float(node, A_SMOOTH_STRENGTH, "Smooth Strength", 0.5f, 0.f, 1.f);

  node.set_current_category("Graph Modifiers");
  add_bool(node, A_ENABLE_DECIMATE, "Decimate", true);
  add_int(node, A_DECIMATE_SAMPLING, "Decimate Sampling", 16, 2, 64);
  add_bool(node, A_FRACTALIZE, "Fractalize", true);
  add_int(node, A_FRACTALIZE_ITERATIONS, "Fractalize Iterations", 2, 1, 6);
  add_float(node, A_FRACTALIZE_SIGMA, "Fractalize Sigma", 0.15f, 0.f, 1.f);
  add_float(node, A_FRACTALIZE_PERSISTENCE, "Fractalize Persistence", 1.f, 0.1f, 2.f);
  add_bool(node, A_MEANDERIZE, "Meanderize", false);
  add_float(node, A_MEANDER_RATIO, "Meander Ratio", 0.2f, 0.f, 1.f);
  add_float(node, A_MEANDER_NOISE_RATIO, "Meander Noise Ratio", 0.1f, 0.f, 1.f);
  add_int(node, A_MEANDER_ITERATIONS, "Meander Iterations", 1, 1, 5);
  add_int(node, A_MEANDER_EDGE_DIVISIONS, "Meander Edge Divisions", 10, 1, 32);
  add_float(node, A_ENFORCE_DOWNHILL_SLOPE, "Enforce Downhill Slope", 0.001f, 0.f, 0.05f, "{:.4f}");

  node.set_current_category("Carving");
  add_bool(node, A_CARVE_RIVER, "Carve River", true);
  add_float(node, A_WIDTH, "Outlet Width", 0.001f, 1e-5f, 0.1f, "{:.2e}", true);
  add_float(node, A_HEADWATER_WIDTH, "Headwater Width", 0.f, 0.f, 0.05f, "{:.3f}");
  add_float(node, A_WIDTH_EXPONENT, "Width Exponent", 0.5f, 0.1f, 2.f);
  add_float(node, A_DEPTH, "Depth", 0.01f, 1e-5f, 0.2f, "{:.2e}", true);
  add_float(node, A_DEPTH_EXPONENT, "Depth Exponent", 0.2f, 0.1f, 2.f);
  add_float(node, A_SLOPE, "Talus Slope", 8.f, 0.f, FLT_MAX);
  add_float(node, A_SHOULDER_HEIGHT, "Shoulder Height", 0.f, 0.f, 0.1f, "{:.3f}");
  // clang-format on

  set_enabled_by(node, A_USE_SEA_LEVEL, {A_SEA_LEVEL});
  set_enabled_by(node,
                 A_AUTO_EXTRACT,
                 {A_AREA_THRESHOLD,
                  A_SLOPE_EXPONENT,
                  A_MIN_STRAHLER_ORDER,
                  A_MIN_REACH_LENGTH,
                  A_MAX_BASINS});
  set_enabled_by(node, A_ENABLE_DECIMATE, {A_DECIMATE_SAMPLING});
  set_enabled_by(node,
                 A_FRACTALIZE,
                 {A_FRACTALIZE_ITERATIONS, A_FRACTALIZE_SIGMA, A_FRACTALIZE_PERSISTENCE});
  set_enabled_by(node,
                 A_MEANDERIZE,
                 {A_MEANDER_RATIO,
                  A_MEANDER_NOISE_RATIO,
                  A_MEANDER_ITERATIONS,
                  A_MEANDER_EDGE_DIVISIONS});
  set_enabled_by(node,
                 A_CARVE_RIVER,
                 {A_WIDTH,
                  A_HEADWATER_WIDTH,
                  A_WIDTH_EXPONENT,
                  A_DEPTH,
                  A_DEPTH_EXPONENT,
                  A_SLOPE,
                  A_SHOULDER_HEIGHT});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_extract_river_network_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in          = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_sources     = node.get_value_ref<hmap::Cloud>(P_SOURCES);
  const auto *p_rain        = node.get_value_ref<hmap::VirtualArray>(P_RAIN);
  auto       *p_out         = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  auto       *p_water_depth = node.get_value_ref<hmap::VirtualArray>(P_WATER_DEPTH);

  if (!p_in || !p_out || !p_water_depth)
    return;

  // --- Parameters

  hmap::RiverNetworkConfig config;
  config.seed                = static_cast<std::uint32_t>(node.val<int>(A_SEED));
  config.use_sea_level       = node.val<bool>(A_USE_SEA_LEVEL);
  config.sea_level           = node.val<float>(A_SEA_LEVEL);
  config.seed_borders        = node.val<bool>(A_SEED_BORDERS);
  config.stochastic_exponent = node.val<float>(A_STOCHASTIC_EXPONENT);
  config.lake_handling       = node.val_enum<hmap::LakeHandling>(A_LAKE_HANDLING);

  config.auto_extract       = node.val<bool>(A_AUTO_EXTRACT);
  config.area_threshold     = node.val<float>(A_AREA_THRESHOLD);
  config.slope_exponent     = node.val<float>(A_SLOPE_EXPONENT);
  config.min_strahler_order = node.val<int>(A_MIN_STRAHLER_ORDER);
  config.min_reach_length   = node.val<float>(A_MIN_REACH_LENGTH);
  config.max_basins         = node.val<int>(A_MAX_BASINS);
  config.source_snap_radius = node.val<float>(A_SOURCE_SNAP_RADIUS);

  config.simplify_tolerance = node.val<float>(A_SIMPLIFY_TOLERANCE);
  config.smooth_iterations  = node.val<int>(A_SMOOTH_ITERATIONS);
  config.smooth_strength    = node.val<float>(A_SMOOTH_STRENGTH);

  if (p_sources)
  {
    config.auto_extract = false;
    const auto xs       = p_sources->get_x();
    const auto ys       = p_sources->get_y();
    config.sources.reserve(xs.size());
    for (size_t i = 0; i < xs.size(); ++i)
      config.sources.emplace_back(xs[i], ys[i]);
  }

  const bool  enable_decimate        = node.val<bool>(A_ENABLE_DECIMATE);
  const int   decimate_sampling      = node.val<int>(A_DECIMATE_SAMPLING);
  const bool  fractalize             = node.val<bool>(A_FRACTALIZE);
  const int   fractalize_iterations  = node.val<int>(A_FRACTALIZE_ITERATIONS);
  const float fractalize_sigma       = node.val<float>(A_FRACTALIZE_SIGMA);
  const float fractalize_persistence = node.val<float>(A_FRACTALIZE_PERSISTENCE);
  const bool  meanderize             = node.val<bool>(A_MEANDERIZE);
  const float meander_ratio          = node.val<float>(A_MEANDER_RATIO);
  const float meander_noise_ratio    = node.val<float>(A_MEANDER_NOISE_RATIO);
  const int   meander_iterations     = node.val<int>(A_MEANDER_ITERATIONS);
  const int   meander_edge_divisions = node.val<int>(A_MEANDER_EDGE_DIVISIONS);
  const float downhill_slope         = node.val<float>(A_ENFORCE_DOWNHILL_SLOPE);

  const bool  carve_river     = node.val<bool>(A_CARVE_RIVER);
  const float width           = node.val<float>(A_WIDTH);
  const float headwater_width = node.val<float>(A_HEADWATER_WIDTH);
  const float width_exponent  = node.val<float>(A_WIDTH_EXPONENT);
  const float depth           = node.val<float>(A_DEPTH);
  const float depth_exponent  = node.val<float>(A_DEPTH_EXPONENT);
  const float talus           = node.val_talus(A_SLOPE);
  const float shoulder_height = node.val<float>(A_SHOULDER_HEIGHT);

  // --- Extract river network (global FlowGraph)

  hmap::RiverNetwork network;

  hmap::for_each_tile(
      {p_in, p_rain},
      {},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>,
          const hmap::UvTile &)
      {
        auto [pa_in, pa_rain] = unpack<2>(p_arrays_in);
        network               = hmap::extract_river_network(*pa_in, config, pa_rain);
      },
      node.cfg().cm_single_array);

  // --- Apply graph modifiers before carving

  hmap::Graph graph = std::move(network.graph);

  if (!graph.empty())
  {
    if (enable_decimate)
      graph = hmap::decimate_vw(graph, decimate_sampling);

    if (fractalize)
      graph = hmap::fractalize(graph,
                               fractalize_iterations,
                               config.seed,
                               fractalize_sigma,
                               /* orientation */ 0,
                               fractalize_persistence);

    if (meanderize)
      graph = hmap::meanderize(graph,
                               meander_ratio,
                               meander_noise_ratio,
                               config.seed,
                               meander_iterations,
                               meander_edge_divisions);

    if (downhill_slope > 0.f)
      graph.enforce_downhill_elevation(downhill_slope);
  }

  // --- Carve river network

  hmap::for_each_tile(
      {p_in},
      {p_out},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region)
      {
        auto [pa_in]  = unpack<1>(p_arrays_in);
        auto [pa_out] = unpack<1>(p_arrays_out);

        *pa_out = *pa_in;

        if (!carve_river || graph.empty())
          return;

        hmap::carve_river(*pa_out,
                          graph,
                          talus,
                          width,
                          headwater_width,
                          width_exponent,
                          depth,
                          depth_exponent,
                          shoulder_height,
                          /* p_noise_r */ nullptr,
                          /* p_river_mask */ nullptr,
                          region.uv_rect);
      },
      node.cfg().cm_single_array);

  p_out->sync_overlap_buffers();

  // --- Water depth

  if (!carve_river || graph.empty())
  {
    hmap::for_each_tile(
        {},
        {p_water_depth},
        [&](std::vector<const hmap::Array *>,
            std::vector<hmap::Array *> p_arrays_out,
            const hmap::UvTile &)
        {
          auto [pa_water_depth] = unpack<1>(p_arrays_out);
          *pa_water_depth       = 0.f;
        },
        node.cfg().cm_cpu);
  }
  else
  {
    hmap::for_each_tile(
        {p_in, p_out},
        {p_water_depth},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile &)
        {
          auto [pa_in, pa_out]  = unpack<2>(p_arrays_in);
          auto [pa_water_depth] = unpack<1>(p_arrays_out);

          *pa_water_depth = hmap::maximum(*pa_in - *pa_out, 0.f);
        },
        node.cfg().cm_cpu);
  }

  p_water_depth->sync_overlap_buffers();
}

} // namespace hesiod
