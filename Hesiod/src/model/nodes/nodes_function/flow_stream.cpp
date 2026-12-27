/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/carving.hpp"
#include "highmap/geometry/graph.hpp"
#include "highmap/hydrology/hydrology.hpp"
#include "highmap/terrain_tri_mesh.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN          = "input";
constexpr const char *P_OUT         = "output";
constexpr const char *P_SOURCES     = "sources";
constexpr const char *P_WATER_DEPTH = "water_depth";

constexpr const char *A_CONTROL_POINTS_DENSITY   = "control_points_density";
constexpr const char *A_DEPTH                    = "depth";
constexpr const char *A_DISTANCE_EXPONENT        = "distance_exponent";
constexpr const char *A_ELEVATION_RATIO          = "elevation_ratio";
constexpr const char *A_FAVOR_DOMAIN_CENTER      = "favor_domain_center";
constexpr const char *A_FAVOR_STREAM_MERGING     = "favor_stream_merging";
constexpr const char *A_RADIAL_PROFILE           = "radial_profile";
constexpr const char *A_RADIAL_PROFILE_PARAMETER = "radial_profile_parameter";
constexpr const char *A_SEED                     = "seed";
constexpr const char *A_SLOPE                    = "slope";
constexpr const char *A_TRUNCATE_MERGING_PATHS   = "truncate_merging_paths";
constexpr const char *A_UPWARD_PENALIZATION      = "upward_penalization";
constexpr const char *A_VALLEY_FACTOR            = "valley_factor";
constexpr const char *A_VALLEY_RADIUS            = "valley_radius";
constexpr const char *A_WIDTH                    = "width";
constexpr const char *A_WIDTH_EXPONENT           = "width_exponent";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_flow_stream_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::Cloud>(gnode::PortType::IN, P_SOURCES);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_WATER_DEPTH, CONFIG(node));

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
  add_float(node, A_DISTANCE_EXPONENT, "Distance Exponent", 1.f, 0.1f, 4.f);
  add_float(node, A_UPWARD_PENALIZATION, "Upward Penalization", 1000.f, 0.f, 1000.f);
  add_bool(node, A_FAVOR_DOMAIN_CENTER, "Favor Domain Center", true);

  node.set_current_category("Stream Merging");
  add_bool(node, A_FAVOR_STREAM_MERGING, "Favor Stream Merging", true);
  add_float(node, A_VALLEY_RADIUS, "Valley Radius", 0.05f, 0.001f, 0.2f);
  add_float(node, A_VALLEY_FACTOR, "Valley Factor", 2.f, 0.01f, 4.f);
  add_bool(node, A_TRUNCATE_MERGING_PATHS, "Truncate Merging Streams", true);

  set_enabled_by(node, A_FAVOR_STREAM_MERGING, {A_VALLEY_RADIUS, A_VALLEY_FACTOR});

  node.set_current_category("Riverbed");
  add_float(node, A_DEPTH, "Depth", 0.02f, 0.f, 0.2f);
  add_float(node, A_SLOPE, "Slope", 0.5f, 0.01f, 10.f);

  node.set_current_category("Carving");
  add_float(node, A_WIDTH, "Width", 0.02f, 0.001f, 0.2f);
  add_float(node, A_WIDTH_EXPONENT, "Width Exponent", 2.f, 0.1f, 3.f);
  add_enum(node, A_RADIAL_PROFILE, "Radial Profile", enum_mappings.radial_profile_map, "Smoothstep Upper");
  add_float(node, A_RADIAL_PROFILE_PARAMETER, "Profile Sharpness", 2.f, 0.f, 8.f);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_flow_stream_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  const auto *p_in          = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_cloud       = node.get_value_ref<hmap::Cloud>(P_SOURCES);
  auto       *p_out         = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  auto       *p_water_depth = node.get_value_ref<hmap::VirtualArray>(P_WATER_DEPTH);

  if (!p_in)
    return;

  if (!p_cloud || p_cloud->empty())
  {
    p_out->copy_from(*p_in, node.cfg().cm_cpu);
    p_water_depth->fill(0.f, node.cfg().cm_cpu);
    p_out->sync_overlap_buffers();
    p_water_depth->sync_overlap_buffers();
    return;
  }

  // --- Parameters

  // clang-format off
  const auto seed                 = static_cast<std::uint32_t>(node.val<int>(A_SEED));
  const auto n_pixels = static_cast<size_t>(p_in->shape.x) *
                        static_cast<size_t>(p_in->shape.y);
  const auto control_points_density = node.val<float>(A_CONTROL_POINTS_DENSITY);
  const auto control_points_count   = std::max<size_t>(
      100,
      static_cast<size_t>(std::round(control_points_density * n_pixels)));
  const auto elevation_ratio      = node.val<float>(A_ELEVATION_RATIO);
  const auto distance_exponent    = node.val<float>(A_DISTANCE_EXPONENT);
  const auto upward_penalization  = node.val<float>(A_UPWARD_PENALIZATION);
  const auto favor_domain_center  = node.val<bool>(A_FAVOR_DOMAIN_CENTER);
  const auto favor_stream_merging = node.val<bool>(A_FAVOR_STREAM_MERGING);
  const auto valley_radius        = node.val<float>(A_VALLEY_RADIUS);
  const auto valley_factor        = node.val<float>(A_VALLEY_FACTOR);
  const auto truncate_merging     = node.val<bool>(A_TRUNCATE_MERGING_PATHS);

  const auto depth                    = node.val<float>(A_DEPTH);
  const auto talus                    = node.val_talus(A_SLOPE);
  const auto width                    = node.val<float>(A_WIDTH);
  const auto width_exponent           = node.val<float>(A_WIDTH_EXPONENT);
  const auto radial_profile           = node.val_enum<hmap::RadialProfile>(A_RADIAL_PROFILE);
  const auto radial_profile_parameter = node.val<float>(A_RADIAL_PROFILE_PARAMETER);
  // clang-format on

  // --- Flow stream paths

  std::vector<glm::vec2> sources;
  sources.reserve(p_cloud->size());

  for (const auto &p : *p_cloud)
    sources.emplace_back(p.x, p.y);

  // one mesh for all the sources (it only depends on the seed), each stream
  // being attracted by the previous ones
  hmap::TerrainTriMesh mesh;

  hmap::for_each_tile(
      {p_in},
      {},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>,
          const hmap::UvTile  &region,
          hmap::ICommunicator &comm)
      {
        auto [pa_in] = hmap::unpack<1>(p_arrays_in);

        hmap::TerrainTriMesh
            tile_mesh = hmap::generate_terrain_tri_mesh_from_heightmap_random(
                *pa_in,
                control_points_count,
                seed,
                region,
                &comm);

        if (comm.rank() == 0)
          mesh = std::move(tile_mesh);
      },
      node.cfg().cm_cpu);

  std::vector<hmap::Path> path_list = hmap::flow_streams(mesh,
                                                         sources,
                                                         elevation_ratio,
                                                         distance_exponent,
                                                         upward_penalization,
                                                         favor_domain_center,
                                                         favor_stream_merging,
                                                         valley_radius,
                                                         valley_factor,
                                                         truncate_merging);

  // --- Stream graph

  for (auto &path : path_list)
  {
    path.enforce_monotonic_values(true);
  }

  hmap::Graph stream_graph = hmap::hydrology_paths_to_graph(path_list, 1e-3f);

  // enforce strict monotonic downflow along all stream branches
  stream_graph.enforce_downhill_elevation(0.01f);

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

        if (stream_graph.empty())
          return;

        hmap::carve_river(*pa_out,
                          stream_graph,
                          talus,
                          /* outlet_width */ width,
                          /* headwater_width */ 0.f,
                          width_exponent,
                          depth,
                          /* depth_exponent */ 0.3f,
                          seed,
                          /* talus_noise_ratio */ 0.05f,
                          radial_profile,
                          radial_profile_parameter,
                          /* p_river_mask */ nullptr,
                          region.uv_rect);
      },
      node.cfg().cm_cpu);

  p_out->sync_overlap_buffers();

  hmap::for_each_tile(
      {p_in, p_out},
      {p_water_depth},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region)
      {
        auto [pa_in, pa_out]  = unpack<2>(p_arrays_in);
        auto [pa_water_depth] = unpack<1>(p_arrays_out);

        if (stream_graph.empty())
        {
          *pa_water_depth = 0.f;
          return;
        }

        *pa_water_depth = *pa_in - *pa_out;
      },
      node.cfg().cm_cpu);

  // p_water_depth->sync_overlap_buffers();
}

} // namespace hesiod
