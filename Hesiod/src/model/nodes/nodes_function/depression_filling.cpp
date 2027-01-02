/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/gpu_fallback.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN       = "input";
constexpr const char *P_OUT      = "output";
constexpr const char *P_FILL_MAP = "fill map";

constexpr const char *A_REMAP_FILL_MAP              = "remap fill map";
constexpr const char *A_SMOOTHING                   = "smoothing";
constexpr const char *A_USE_DISTRIBUTED_COMPUTATION = "use_distributed_computation";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_depression_filling_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_FILL_MAP, CONFIG(node));

  // --- Attributes

  // clang-format off
  add_bool(node, A_SMOOTHING, "Smoothing", false);
  add_bool(node, A_REMAP_FILL_MAP, "Remap Fill Map", true);
  // clang-format on

  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});

  // --- Advanced parameters

  node.set_current_category("Advanced");
  add_bool(node, A_USE_DISTRIBUTED_COMPUTATION, "Use Distributed Algorithm", false);
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_depression_filling_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  auto *p_in       = node.get_value_ref<hmap::VirtualArray>(P_IN);
  auto *p_out      = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  auto *p_fill_map = node.get_value_ref<hmap::VirtualArray>(P_FILL_MAP);

  if (!p_in || !p_out || !p_fill_map)
    return;

  // --- Params

  // clang-format off
  const auto smoothing                  = node.val<bool>(A_SMOOTHING);
  const auto remap_fill_map             = node.val<bool>(A_REMAP_FILL_MAP);
  const auto use_distributed_computation = node.val<bool>(A_USE_DISTRIBUTED_COMPUTATION);
  // clang-format on

  const auto cm = use_distributed_computation ? node.cfg().cm_cpu
                                              : node.cfg().cm_single_array;

  // --- Compute

  hmap::for_each_tile(
      {p_in},
      {p_out, p_fill_map},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_in]               = unpack<1>(p_arrays_in);
        auto [pa_out, pa_fill_map] = unpack<2>(p_arrays_out);

        auto compute_cpu = [&]()
        {
          *pa_out = *pa_in;
          hmap::depression_filling_priority_flood(*pa_out,
                                                  smoothing,
                                                  true, // outflow_left
                                                  true, // ...
                                                  true, // ...
                                                  true, // ...
                                                  region,
                                                  comm);
        };

        // the tiles of the distributed algorithm exchange their borders, on the CPU
        if (use_distributed_computation)
          compute_cpu();
        else
          compute_gpu_or_cpu(
              node,
              [&]()
              {
                *pa_out = *pa_in;
                hmap::gpu::depression_filling(*pa_out, smoothing);
              },
              compute_cpu);

        *pa_fill_map = *pa_out - *pa_in;
      },
      cm);

  // --- Post-process

  post_process_heightmap(node, *p_out, p_in);

  if (remap_fill_map)
    p_fill_map->remap(0.f, 1.f, node.cfg().cm_cpu);
}

} // namespace hesiod
