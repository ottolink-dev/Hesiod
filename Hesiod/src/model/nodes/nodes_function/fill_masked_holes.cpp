/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/synthesis.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN   = "input";
constexpr const char *P_MASK = "mask";
constexpr const char *P_OUT  = "output";

constexpr const char *A_DURATION  = "duration";
constexpr const char *A_TOLERANCE = "tolerance";
constexpr const char *A_OMEGA     = "omega";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_fill_masked_holes_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Main");
  add_float(node, A_DURATION, "Duration", 1.f, 0.05f, 6.f);
  add_float(node, A_TOLERANCE, "Tolerance", 1e-5f, 1e-7f, 1e-2f, "{:.1e}", true);
  add_float(node, A_OMEGA, "Relaxation Factor", 0.f, 0.f, 2.f);
  // clang-format on

  setup_pre_process_mask_attributes(node);
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_fill_masked_holes_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in   = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_mask = node.get_value_ref<hmap::VirtualArray>(P_MASK);
  auto       *p_out  = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in || !p_mask)
    return;

  // --- Parameters

  const auto  duration       = node.val<float>(A_DURATION);
  const int   iterations_max = int(duration * p_out->shape.x);
  const float tolerance      = node.val<float>(A_TOLERANCE);
  const float omega          = node.val<float>(A_OMEGA);

  // --- Prepare mask

  hmap::VirtualArray mask_default = pre_process_mask(node, p_mask, *p_in);
  if (!mask_default.empty())
    p_mask = &mask_default;

  // --- Compute

  hmap::for_each_tile(
      {p_in, p_mask},
      {p_out},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_in, pa_mask] = unpack<2>(p_arrays_in);
        auto [pa_out]         = unpack<1>(p_arrays_out);

        *pa_out = *pa_in;

        for (int k = 0; k < pa_out->size(); ++k)
          if (pa_mask->vector[k] != 0.f)
            pa_out->vector[k] = 0.f;

        const int sync_interval = 1;

        hmap::gpu::fill_masked_holes(*pa_out,
                                     *pa_mask,
                                     iterations_max,
                                     tolerance,
                                     omega,
                                     sync_interval,
                                     region,
                                     comm);
      },
      node.cfg().cm_gpu);

  // --- Post-process

  p_out->sync_overlap_buffers();
  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
