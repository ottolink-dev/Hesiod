/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion/strata_erosion.hpp"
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

constexpr const char *P_IN      = "input";
constexpr const char *P_MASK    = "mask";
constexpr const char *P_DX      = "dx";
constexpr const char *P_DY      = "dy";
constexpr const char *P_SCALING = "scaling";
constexpr const char *P_OUT     = "output";

constexpr const char *A_AMPLITUDE       = "amplitude";
constexpr const char *A_WIDTH           = "width";
constexpr const char *A_EDT_EXPONENT    = "edt_exponent";
constexpr const char *A_RADIUS          = "prefilter_radius";
constexpr const char *A_FAST_APPROX     = "fast_approx";
constexpr const char *A_DEFAULT_SCALING = "default_scaling";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_watershed_ridge_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DX);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DY);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_SCALING);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Main");
  add_float(node, A_AMPLITUDE, "Amplitude", 0.05f, 0.f, 1.f);
  add_float(node, A_WIDTH, "Width", 0.1f, 0.f, 0.5f);
  add_float(node, A_EDT_EXPONENT, "EDT Exponent", 0.5f, 0.01f, 2.f);
  add_float(node, A_RADIUS, "Prefilter Radius", 0.2f, 0.f, 0.5f);
  add_bool(node, A_FAST_APPROX, "Fast Approximation", false);
  add_bool(node, A_DEFAULT_SCALING, "Enable Default Scaling", true);
  // clang-format on

  setup_default_noise(node, {.noise_amp = 0.05f, .kw = 8.f, .smoothness = 0.2f});
  setup_pre_process_mask_attributes(node);
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_watershed_ridge_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in      = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_mask    = node.get_value_ref<hmap::VirtualArray>(P_MASK);
  const auto *p_dx      = node.get_value_ref<hmap::VirtualArray>(P_DX);
  const auto *p_dy      = node.get_value_ref<hmap::VirtualArray>(P_DY);
  auto       *p_scaling = node.get_value_ref<hmap::VirtualArray>(P_SCALING);
  auto       *p_out     = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in || !p_out)
    return;

  // --- Parameters

  const int   nx              = p_out->shape.x;
  const float amplitude       = node.val<float>(A_AMPLITUDE);
  const float width_pixels    = static_cast<float>(nx) * node.val<float>(A_WIDTH);
  const float edt_exponent    = node.val<float>(A_EDT_EXPONENT);
  const int   ir              = node.val_pixel_radius(A_RADIUS);
  const bool  fast_approx     = node.val<bool>(A_FAST_APPROX);
  const bool  default_scaling = node.val<bool>(A_DEFAULT_SCALING);

  // --- Prepare mask

  hmap::VirtualArray mask_default = pre_process_mask(node, p_mask, *p_in);
  if (!mask_default.empty())
    p_mask = &mask_default;

  // --- Prepare default scaling

  hmap::VirtualArray scaling_default(CONFIG(node));

  if (!p_scaling && default_scaling)
  {
    auto options = DefaultMapOptions{.map_type       = DefaultMapOptions::Type::DMT_PULSE,
                                     .inverse_output = true};
    generate_map(node, p_scaling, scaling_default, options);
  }

  // --- Resolve default noise for domain warp

  hmap::VirtualArray noise_default_x(CONFIG(node));
  hmap::VirtualArray noise_default_y(CONFIG(node));

  generate_noise(node, p_dx, noise_default_x, 0);
  generate_noise(node, p_dy, noise_default_y, 1);

  // --- Compute

  const float hmin = p_in->min(node.cfg().cm_cpu);
  const float hmax = p_in->max(node.cfg().cm_cpu);

  hmap::for_each_tile(
      {p_in, p_dx, p_dy, p_mask, p_scaling},
      {p_out},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_in, pa_dx, pa_dy, pa_mask, pa_scaling] = unpack<5>(p_arrays_in);
        auto [pa_out]                                   = unpack<1>(p_arrays_out);

        *pa_out = hmap::gpu::watershed_ridge(*pa_in,
                                             pa_mask,
                                             amplitude,
                                             width_pixels,
                                             edt_exponent,
                                             ir,
                                             fast_approx,
                                             pa_dx,
                                             pa_dy,
                                             pa_scaling);
      },
      node.cfg().cm_single_array);

  p_out->remap(hmin, hmax, node.cfg().cm_cpu);

  // --- Post-process

  p_out->sync_overlap_buffers();
  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
