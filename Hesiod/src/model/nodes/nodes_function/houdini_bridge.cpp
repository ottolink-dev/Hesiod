/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General Public
 * License. The full license is in the file LICENSE, distributed with this software. */
#include <cstdint>
#include <exception>
#include <string>

#include "highmap/coord_frame.hpp"
#include "highmap/export/asset.hpp"
#include "highmap/gradient.hpp"
#include "highmap/world/flora/forest.hpp"
#include "highmap/world/rocks/rock_field.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN         = "elevation";
constexpr const char *P_TEX        = "texture";
constexpr const char *P_FOREST     = "forest";
constexpr const char *P_ROCK_FIELD = "rock_field";

constexpr const char *A_PORT                = "port";
constexpr const char *A_ENABLE_TESSELLATION = "enable_tessellation";
constexpr const char *A_MAX_ERROR           = "max_error";
constexpr const char *A_ENABLE_NORMAL_MAP   = "enable_normal_map";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_houdini_bridge_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualTexture>(gnode::PortType::IN, P_TEX);
  node.add_port<hmap::Forest>(gnode::PortType::IN, P_FOREST);
  node.add_port<hmap::RockField>(gnode::PortType::IN, P_ROCK_FIELD);

  // --- Attributes

  int current_port = int(HSD_APP->get_houdini_streamer().get_port());

  node.set_current_category("Main");
  add_int(node, A_PORT, "Communication Port", current_port, 1024, 65535);

  node.set_current_category("Tessellation");
  add_bool(node, A_ENABLE_TESSELLATION, "Enable Tessellation", false);
  add_float(node, A_MAX_ERROR, "Max Error", 1e-3f, 1e-5f, 1e-1f, "{:.2e}", true);

  set_enabled_by(node, A_ENABLE_TESSELLATION, {A_MAX_ERROR});

  node.set_current_category("Material");
  add_bool(node, A_ENABLE_NORMAL_MAP, "Enable Normal Map", true);

  HSD_APP->get_houdini_streamer().start(HSD_APP->get_houdini_streamer().get_port());
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_houdini_bridge_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  auto *p_in         = node.get_value_ref<hmap::VirtualArray>(P_IN);
  auto *p_tex        = node.get_value_ref<hmap::VirtualTexture>(P_TEX);
  auto *p_forest     = node.get_value_ref<hmap::Forest>(P_FOREST);
  auto *p_rock_field = node.get_value_ref<hmap::RockField>(P_ROCK_FIELD);

  if (!p_in)
    return;

  // --- Params

  const auto  port                = std::uint16_t(node.val<int>(A_PORT));
  const bool  enable_tessellation = node.val<bool>(A_ENABLE_TESSELLATION);
  const float max_error           = node.val<float>(A_MAX_ERROR);
  const bool  enable_normal_map   = node.val<bool>(A_ENABLE_NORMAL_MAP);

  // --- Compute

  TcpStreamer &streamer = HSD_APP->get_houdini_streamer();

  const auto *p_frame = dynamic_cast<const hmap::CoordFrame *>(node.get_p_graph());
  const hmap::CoordFrame coord_frame = p_frame ? *p_frame : hmap::CoordFrame{};

  hmap::Array z = p_in->to_array(node.cfg().cm_cpu);

  std::vector<float> raw_tex;
  if (p_tex)
    raw_tex = p_tex->to_raw(node.cfg().cm_cpu);

  std::vector<float> raw_nmap;
  if (enable_normal_map)
    raw_nmap = hmap::normal_map_rgba(z);

  constexpr float vis_ratio = 0.12f;

  auto parse_node_id = [](const std::string &id_str) -> int
  {
    try
    {
      return std::stoi(id_str);
    }
    catch (const std::exception &)
    {
      return 0;
    }
  };

  const int node_id = parse_node_id(node.get_id());

  auto send_scatter_field = [&](const hmap::ScatterField &field, int stream_id)
  {
    if (field.size() == 0)
      return;

    const uint32_t     n_points = static_cast<uint32_t>(field.size());
    std::vector<float> positions;
    std::vector<float> radii;
    positions.reserve(size_t(n_points) * 3);
    radii.reserve(n_points);

    for (uint32_t i = 0; i < n_points; ++i)
    {
      const auto &item = field[i];
      int ix = std::clamp(int(item.position.x * float(z.shape.x - 1)), 0, z.shape.x - 1);
      int iy = std::clamp(int(item.position.y * float(z.shape.y - 1)), 0, z.shape.y - 1);

      positions.push_back(item.position.x);
      positions.push_back(item.position.y);
      positions.push_back(z(ix, iy) * vis_ratio);
      radii.push_back(item.radius);
    }

    QMetaObject::invokeMethod(&streamer,
                              [&streamer,
                               port,
                               positions = std::move(positions),
                               radii     = std::move(radii),
                               n_points,
                               stream_id,
                               coord_frame]()
                              {
                                streamer.start(port);
                                streamer.send_cloud(positions.data(),
                                                    radii.data(),
                                                    n_points,
                                                    stream_id,
                                                    coord_frame);
                              });
  };

  if (p_forest)
    send_scatter_field(*p_forest, node_id);

  if (p_rock_field)
    send_scatter_field(*p_rock_field, node_id + 100000);

  if (enable_tessellation)
  {
    hmap::HeightmapMesh mesh = hmap::build_mesh(z,
                                                hmap::MeshType::TRI_OPTIMIZED,
                                                vis_ratio,
                                                max_error,
                                                true,
                                                true,
                                                true);

    const uint32_t n_vertices  = static_cast<uint32_t>(mesh.vertices.size() / 3);
    const uint32_t n_triangles = static_cast<uint32_t>(mesh.indices.size() / 3);

    QMetaObject::invokeMethod(&streamer,
                              [&streamer,
                               port,
                               vertices = std::move(mesh.vertices),
                               uvs      = std::move(mesh.uvs),
                               indices  = std::move(mesh.indices),
                               n_vertices,
                               n_triangles,
                               raw_tex  = std::move(raw_tex),
                               raw_nmap = std::move(raw_nmap),
                               shape    = node.cfg().shape,
                               id       = node_id,
                               coord_frame]()
                              {
                                streamer.start(port);
                                streamer.send_mesh(
                                    vertices.data(),
                                    uvs.data(),
                                    indices.data(),
                                    n_vertices,
                                    n_triangles,
                                    raw_tex.empty() ? nullptr : raw_tex.data(),
                                    raw_nmap.empty() ? nullptr : raw_nmap.data(),
                                    shape.x,
                                    shape.y,
                                    id,
                                    coord_frame);
                              });
  }
  else
  {
    z *= vis_ratio;

    // the streamer and its socket belong to the GUI thread
    QMetaObject::invokeMethod(&streamer,
                              [&streamer,
                               port,
                               z        = std::move(z.vector),
                               raw_tex  = std::move(raw_tex),
                               raw_nmap = std::move(raw_nmap),
                               shape    = node.cfg().shape,
                               id       = node_id,
                               coord_frame]()
                              {
                                // only restart if the port is changed
                                streamer.start(port);

                                streamer.send_heightmap_and_texture(
                                    z.data(),
                                    raw_tex.empty() ? nullptr : raw_tex.data(),
                                    shape.x,
                                    shape.y,
                                    id,
                                    raw_nmap.empty() ? nullptr : raw_nmap.data(),
                                    coord_frame);
                              });
  }
}

} // namespace hesiod
