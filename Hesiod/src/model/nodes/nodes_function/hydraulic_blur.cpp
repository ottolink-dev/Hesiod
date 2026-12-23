/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/gpu_fallback.hpp"
#include "hesiod/model/nodes/post_process.hpp"
#include "hesiod/profiling.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------
constexpr const char *P_IN  = "input";
constexpr const char *P_OUT = "output";

constexpr const char *A_K_SMOOTHING = "k_smoothing";
constexpr const char *A_RADIUS      = "radius";
constexpr const char *A_VMAX        = "vmax";

void setup_hydraulic_blur_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // port(s)
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // attribute(s)
  add_float(node, A_RADIUS, "radius", 0.1f, 0.01f, 0.5f);
  add_float(node, A_VMAX, "vmax", 0.5f, -1.f, 2.f);
  add_float(node, A_K_SMOOTHING, "k_smoothing", 0.1f, 0.f, 1.f);

  setup_normalize_during_processing_attribute(node);
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

void compute_hydraulic_blur_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  const auto *p_in  = node.get_value_ref<hmap::VirtualArray>(P_IN);
  auto       *p_out = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in)
    return;

  const auto *p_in_raw = p_in;

  NormalizeDuringProcessingContext norm_ctx;
  p_in = norm_ctx.begin(node, p_in);

  float zmin, zmax;
  {
    HSD_PROFILE_ZONE("HydraulicBlur::input_range");
    zmin = p_in->min(node.cfg().cm_cpu);
    zmax = p_in->max(node.cfg().cm_cpu);
  }

  hmap::for_each_tile(
      {p_in},
      {p_out},
      [&node](std::vector<const hmap::Array *> p_arrays_in,
              std::vector<hmap::Array *>       p_arrays_out,
              const hmap::UvTile &)
      {
        auto [pa_in]         = unpack<1>(p_arrays_in);
        auto [pa_out]        = unpack<1>(p_arrays_out);
        const float a_radius = node.val<float>(A_RADIUS);
        const float a_k      = node.val<float>(A_K_SMOOTHING);

        // hmap::hydraulic_blur is declared with (radius, vmax) but defined with
        // (vmax, radius): the filter radius is the second value. It is relative to the
        // width of the array, which used to be a tile and is now the whole map
        const float a_vmax = node.val<float>(A_VMAX) * mean_tile_width(node.cfg()) /
                             float(pa_in->shape.x);

        compute_gpu_or_cpu(
            node,
            [&]()
            {
              *pa_out = *pa_in;
              hmap::gpu::hydraulic_blur(*pa_out, a_radius, a_vmax, a_k);
            },
            [&]()
            {
              *pa_out = *pa_in;
              hmap::hydraulic_blur(*pa_out, a_radius, a_vmax, a_k);
            });
      },
      node.cfg().cm_gpu);

  // preverse input elevation range
  {
    HSD_PROFILE_ZONE("HydraulicBlur::remap");
    p_out->remap(zmin, zmax, node.cfg().cm_cpu);
  }

  // post-process
  {
    HSD_PROFILE_ZONE("HydraulicBlur::post_process");
    p_out->sync_overlap_buffers();
    norm_ctx.end(node, *p_out);
    post_process_heightmap(node, *p_out, p_in_raw);
  }
}

} // namespace hesiod
