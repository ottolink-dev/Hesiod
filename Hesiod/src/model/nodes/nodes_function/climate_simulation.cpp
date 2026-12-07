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

constexpr const char *P_ELEVATION     = "elevation";
constexpr const char *P_WATER_MASK    = "water_mask";
constexpr const char *P_TEMPERATURE   = "temperature";
constexpr const char *P_MOISTURE      = "moisture";
constexpr const char *P_PRECIPITATION = "precipitation";

constexpr const char *A_ANGLE        = "angle";
constexpr const char *A_SPEED        = "speed";
constexpr const char *A_CHANNELING   = "channeling";
constexpr const char *A_SAT_SCALE    = "sat_scale";
constexpr const char *A_EVAP_RATE    = "evap_rate";
constexpr const char *A_PRECIP_RATE  = "precip_rate";
constexpr const char *A_N_ITER       = "n_iter";
constexpr const char *A_DT           = "dt";
constexpr const char *A_UPLIFT_SCALE = "uplift_scale";
constexpr const char *A_NORMALIZE    = "normalize";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_climate_simulation_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_WATER_MASK);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_TEMPERATURE, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_MOISTURE, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_PRECIPITATION, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Wind");
  add_angle(node, A_ANGLE, "Wind Angle", 0.f, -180.f, 180.f);
  add_float(node, A_SPEED, "Wind Speed", 1.f, 0.f, 5.f);
  add_float(node, A_CHANNELING, "Channeling", 0.75f, 0.f, 1.f);

  node.set_current_category("Moisture");
  add_float(node, A_SAT_SCALE, "Saturation Scale", 2.f, 0.f, 10.f);
  add_float(node, A_EVAP_RATE, "Evaporation Rate", 0.05f, 0.f, 1.f);
  add_float(node, A_PRECIP_RATE, "Precipitation Rate", 0.2f, 0.f, 1.f);
  add_float(node, A_UPLIFT_SCALE, "Uplift Scale", 1.f, 0.f, 5.f);

  node.set_current_category("Advanced");
  add_int(node, A_N_ITER, "Iterations", 64, 1, 512);
  add_float(node, A_DT, "Time Step", 1.f, 0.1f, 5.f);
  add_bool(node, A_NORMALIZE, "Normalize", true);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_climate_simulation_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_z          = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);
  const auto *p_water_mask = node.get_value_ref<hmap::VirtualArray>(P_WATER_MASK);
  auto       *p_temp       = node.get_value_ref<hmap::VirtualArray>(P_TEMPERATURE);
  auto       *p_moisture   = node.get_value_ref<hmap::VirtualArray>(P_MOISTURE);
  auto       *p_precip     = node.get_value_ref<hmap::VirtualArray>(P_PRECIPITATION);

  if (!p_z || !p_temp || !p_moisture || !p_precip)
    return;

  // --- Parameters

  const float angle        = node.val<float>(A_ANGLE);
  const float speed        = node.val<float>(A_SPEED);
  const float channeling   = node.val<float>(A_CHANNELING);
  const float sat_scale    = node.val<float>(A_SAT_SCALE);
  const float evap_rate    = node.val<float>(A_EVAP_RATE);
  const float precip_rate  = node.val<float>(A_PRECIP_RATE);
  const int   n_iter       = node.val<int>(A_N_ITER);
  const float dt           = node.val<float>(A_DT);
  const float uplift_scale = node.val<float>(A_UPLIFT_SCALE);
  const bool  normalize    = node.val<bool>(A_NORMALIZE);

  // --- Compute

  hmap::for_each_tile(
      {p_z, p_water_mask},
      {p_temp, p_moisture, p_precip},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_z, pa_water_mask]          = unpack<2>(p_arrays_in);
        auto [pa_temp, pa_moist, pa_precip] = unpack<3>(p_arrays_out);

        *pa_temp  = hmap::temperature(*pa_z, region, comm);
        *pa_moist = hmap::gpu::moisture(*pa_z,
                                        *pa_temp,
                                        angle,
                                        speed,
                                        sat_scale,
                                        evap_rate,
                                        precip_rate,
                                        n_iter,
                                        dt,
                                        pa_water_mask,
                                        uplift_scale,
                                        pa_precip,
                                        normalize,
                                        channeling,
                                        region,
                                        comm);
      },
      node.cfg().cm_gpu);
}

} // namespace hesiod
