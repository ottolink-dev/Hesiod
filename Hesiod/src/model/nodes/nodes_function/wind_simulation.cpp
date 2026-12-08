/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/climate.hpp"
#include "highmap/opencl/gpu_opencl.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION = "elevation";
constexpr const char *P_ROUGHNESS = "roughness";
constexpr const char *P_SPEED     = "speed";
constexpr const char *P_U         = "u";
constexpr const char *P_V         = "v";
constexpr const char *P_W         = "w";

constexpr const char *A_ANGLE       = "angle";
constexpr const char *A_SPEED       = "speed";
constexpr const char *A_LAYER_DEPTH = "layer_depth";
constexpr const char *A_STABILITY   = "stability";
constexpr const char *A_BLOCKING    = "blocking";
constexpr const char *A_CHANNELING  = "channeling";
constexpr const char *A_NZ          = "nz";
constexpr const char *A_V_CYCLES    = "v_cycles";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_wind_simulation_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ROUGHNESS);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_SPEED, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_U, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_V, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_W, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Wind");
  add_angle(node, A_ANGLE, "Wind Angle", 0.f, -180.f, 180.f);
  add_float(node, A_SPEED, "Wind Speed", 1.f, 0.f, 5.f);

  node.set_current_category("Atmosphere");
  add_float(node, A_STABILITY, "Stability", 0.05f, 0.f, 2.f);
  add_float(node, A_BLOCKING, "Blocking", 1.f, 0.f, 1.f);
  add_float(node, A_CHANNELING, "Channeling", 0.75f, 0.f, 1.f);

  node.set_current_category("Advanced");
  add_float(node, A_LAYER_DEPTH, "Layer Depth", 0.25f, 0.01f, 0.5f);
  add_int(node, A_NZ, "Vertical Layers", 6, 2, 16);
  add_int(node, A_V_CYCLES, "Multigrid V-Cycles", 3, 1, 10);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_wind_simulation_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_z         = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);
  const auto *p_roughness = node.get_value_ref<hmap::VirtualArray>(P_ROUGHNESS);
  auto       *p_speed     = node.get_value_ref<hmap::VirtualArray>(P_SPEED);
  auto       *p_u         = node.get_value_ref<hmap::VirtualArray>(P_U);
  auto       *p_v         = node.get_value_ref<hmap::VirtualArray>(P_V);
  auto       *p_w         = node.get_value_ref<hmap::VirtualArray>(P_W);

  if (!p_z || !p_speed || !p_u || !p_v || !p_w)
    return;

  // --- Parameters

  const float angle       = node.val<float>(A_ANGLE);
  const float speed       = node.val<float>(A_SPEED);
  const float layer_depth = node.val<float>(A_LAYER_DEPTH);
  const float stability   = node.val<float>(A_STABILITY);
  const float blocking    = node.val<float>(A_BLOCKING);
  const float channeling  = node.val<float>(A_CHANNELING);
  const int   nz          = node.val<int>(A_NZ);
  const int   v_cycles    = node.val<int>(A_V_CYCLES);

  // --- Compute

  hmap::for_each_tile(
      {p_z, p_roughness},
      {p_speed, p_u, p_v, p_w},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_z, pa_roughness]         = unpack<2>(p_arrays_in);
        auto [pa_speed, pa_u, pa_v, pa_w] = unpack<4>(p_arrays_out);

        *pa_speed = hmap::gpu::wind_simulation_3d(*pa_z,
                                                  angle,
                                                  speed,
                                                  nz,
                                                  layer_depth,
                                                  stability,
                                                  blocking,
                                                  channeling,
                                                  v_cycles,
                                                  pa_roughness,
                                                  pa_u,
                                                  pa_v,
                                                  pa_w,
                                                  region,
                                                  comm);
      },
      node.cfg().cm_gpu);
}

} // namespace hesiod
