/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/hydrology/flow_fixing.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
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

constexpr const char *A_RIVERBED_SLOPE    = "riverbed_slope";
constexpr const char *A_CARVE_RATIO       = "carve_ratio";
constexpr const char *A_ORDER_DEPRESSIONS = "order_depressions";
constexpr const char *A_CARVE_RIVERBED    = "carve_riverbed";
constexpr const char *A_TALUS_RIVERBANK   = "talus_riverbank";
constexpr const char *A_SHOULDER_HEIGHT   = "shoulder_height";
constexpr const char *A_OUTLET_WIDTH      = "outlet_width";
constexpr const char *A_WIDTH_EXPONENT    = "width_exponent";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_flow_fixing_priority_flood_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE_R);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Flow Fixing");
  add_float(node, A_RIVERBED_SLOPE, "Riverbed Slope", 1e-4f, 0.f, 1.f, "{:.2e}", true);
  add_float(node, A_CARVE_RATIO, "Carve Ratio", 1.f, 0.f, 1.f);
  add_bool(node, A_ORDER_DEPRESSIONS, "Order Depressions", true);

  node.set_current_category("Riverbank Carving");
  add_bool(node, A_CARVE_RIVERBED, "Carve Riverbed", false);
  add_float(node, A_TALUS_RIVERBANK, "Riverbank Slope", 8.f, 0.1f, FLT_MAX);
  add_float(node, A_SHOULDER_HEIGHT, "Shoulder Height", 0.f, 0.f, 0.5f);
  add_float(node, A_OUTLET_WIDTH, "Outlet Width", 0.f, 0.f, 0.2f);
  add_float(node, A_WIDTH_EXPONENT, "Width Exponent", 0.5f, 0.1f, 3.f);
  // clang-format on

  set_enabled_by(
      node,
      A_CARVE_RIVERBED,
      {A_TALUS_RIVERBANK, A_SHOULDER_HEIGHT, A_OUTLET_WIDTH, A_WIDTH_EXPONENT});

  setup_default_noise(node, {.noise_amp = 0.8f, .kw = 8.f, .smoothness = 0.f});
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_flow_fixing_priority_flood_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in      = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_noise_r = node.get_value_ref<hmap::VirtualArray>(P_NOISE_R);
  auto       *p_out     = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in || !p_out)
    return;

  // --- Parameters

  const auto riverbed_talus    = node.val_talus(A_RIVERBED_SLOPE);
  const auto carve_ratio       = node.val<float>(A_CARVE_RATIO);
  const auto order_depressions = node.val<bool>(A_ORDER_DEPRESSIONS);
  const auto carve_riverbed    = node.val<bool>(A_CARVE_RIVERBED);
  const auto talus_riverbank   = node.val_talus(A_TALUS_RIVERBANK);
  const auto shoulder_height   = node.val<float>(A_SHOULDER_HEIGHT);
  const auto outlet_width   = static_cast<float>(node.val_pixel_radius(A_OUTLET_WIDTH));
  const auto width_exponent = node.val<float>(A_WIDTH_EXPONENT);

  // --- Prepare default noise

  hmap::VirtualArray noise_default_r(CONFIG(node));
  std::uint32_t      seed_increment = 0;
  generate_noise(node, p_noise_r, noise_default_r, ++seed_increment);

  // --- Compute

  hmap::for_each_tile(
      {p_in, p_noise_r},
      {p_out},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_in, pa_noise_r] = unpack<2>(p_arrays_in);
        auto [pa_out]            = unpack<1>(p_arrays_out);

        *pa_out = hmap::flow_fixing_priority_flood(*pa_in,
                                                   riverbed_talus,
                                                   carve_ratio,
                                                   order_depressions,
                                                   carve_riverbed,
                                                   talus_riverbank,
                                                   shoulder_height,
                                                   pa_noise_r,
                                                   nullptr,
                                                   outlet_width,
                                                   width_exponent);
      },
      node.cfg().cm_single_array);

  // --- Post-process

  p_out->sync_overlap_buffers();
  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
