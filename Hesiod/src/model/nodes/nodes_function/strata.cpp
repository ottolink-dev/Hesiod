/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/erosion.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/primitives.hpp"
#include "highmap/range.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------
constexpr const char *P_IN   = "input";
constexpr const char *P_MASK = "mask";
constexpr const char *P_OUT  = "output";

constexpr const char *A_ANGLE                = "angle";
constexpr const char *A_APPLY_ELEVATION_MASK = "apply_elevation_mask";
constexpr const char *A_APPLY_RIDGE_MASK     = "apply_ridge_mask";
constexpr const char *A_ENABLE_RIDGE_NOISE   = "enable_ridge_noise";
constexpr const char *A_GAMMA                = "gamma";
constexpr const char *A_GAMMA_NOISE_RATIO    = "gamma_noise_ratio";
constexpr const char *A_KZ                   = "kz";
constexpr const char *A_LACUNARITY           = "lacunarity";
constexpr const char *A_LINEAR_GAMMA         = "linear_gamma";
constexpr const char *A_MASK_GAMMA           = "mask_gamma";
constexpr const char *A_NOISE_AMP            = "noise_amp";
constexpr const char *A_NOISE_KW             = "noise_kw";
constexpr const char *A_OCTAVES              = "octaves";
constexpr const char *A_RIDGE_ANGLE_SHIFT    = "ridge_angle_shift";
constexpr const char *A_RIDGE_CLAMP_VMIN     = "ridge_clamp_vmin";
constexpr const char *A_RIDGE_NOISE_AMP      = "ridge_noise_amp";
constexpr const char *A_RIDGE_NOISE_KW       = "ridge_noise_kw";
constexpr const char *A_RIDGE_REMAP_VMIN     = "ridge_remap_vmin";
constexpr const char *A_SEED                 = "seed";
constexpr const char *A_SLOPE                = "slope";

void setup_strata_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Strata");
  add_angle(node, A_ANGLE, "Angle", 0.f, -180.f, 180.f);
  add_float(node, A_SLOPE, "Slope", 2.f, 0.01f, 10.f);
  add_float(node, A_KZ, "Number of Strata", 1.f, 0.f, FLT_MAX);
  add_float(node, A_GAMMA, "Profile Gamma", 0.5f, 0.01f, 2.f);
  add_bool(node, A_LINEAR_GAMMA, "Use Linear Profile", true);
  add_seed(node, A_SEED, "Seed");

  node.set_current_category("FBM Layers");
  add_int(node, A_OCTAVES, "Octaves", 4, 0, 32);
  add_float(node, A_LACUNARITY, "Lacunarity", 2.f, 0.01f, 4.f);

  node.set_current_category("Noise");
  add_wavenumber(node, A_NOISE_KW, "Spatial Frequency", glm::vec2(4.f, 4.f), 0.f, 32.f, true);
  add_float(node, A_NOISE_AMP, "Noise Amplitude", 0.4f, 0.f, 1.f);
  add_float(node, A_GAMMA_NOISE_RATIO, "Gamma Noise Influence", 0.5f, 0.f, 1.f);

  node.set_current_category("Ridge Noise");
  add_bool(node, A_ENABLE_RIDGE_NOISE, "Enable Ridge Noise", true);
  add_wavenumber(node, A_RIDGE_NOISE_KW, "Ridge Spatial Frequency", glm::vec2(4.f, 1.5f), 0.f, 32.f, false);
  add_float(node, A_RIDGE_ANGLE_SHIFT, "Ridge Angle Shift", 45.f, -180.f, 180.f, "{:.1f}°");
  add_float(node, A_RIDGE_NOISE_AMP, "Ridge Noise Amplitude", 0.4f, 0.f, 1.f);
  add_float(node, A_RIDGE_CLAMP_VMIN, "Ridge Clamp Min", 0.5f, 0.f, 1.f);
  add_float(node, A_RIDGE_REMAP_VMIN, "Ridge Remap Min", 0.6f, 0.f, 1.f);

  node.set_current_category("Masking");
  add_bool(node, A_APPLY_ELEVATION_MASK, "Apply Elevation Mask", true);
  add_bool(node, A_APPLY_RIDGE_MASK, "Apply Ridge Mask", true);
  add_float(node, A_MASK_GAMMA, "Mask Gamma", 1.f, 0.01f, 4.f);
  // clang-format on

  set_enabled_by(node,
                 A_ENABLE_RIDGE_NOISE,
                 {A_RIDGE_NOISE_KW,
                  A_RIDGE_ANGLE_SHIFT,
                  A_RIDGE_NOISE_AMP,
                  A_RIDGE_CLAMP_VMIN,
                  A_RIDGE_REMAP_VMIN});

  // --- Attribute(s) order

  setup_pre_process_mask_attributes(node);
  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = true, .remap_active_state = false});
}

void compute_strata_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  const auto *p_in   = node.get_value_ref<hmap::VirtualArray>(P_IN);
  const auto *p_mask = node.get_value_ref<hmap::VirtualArray>(P_MASK);
  auto       *p_out  = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_in)
    return;

  // prepare mask
  hmap::VirtualArray mask_default = pre_process_mask(node, p_mask, *p_in);
  if (!mask_default.empty())
    p_mask = &mask_default;

  float hmin = p_in->min(node.cfg().cm_cpu);
  float hmax = p_in->max(node.cfg().cm_cpu);

  hmap::for_each_tile(
      {p_in, p_mask},
      {p_out},
      [&node, hmin, hmax](std::vector<const hmap::Array *> p_arrays_in,
                          std::vector<hmap::Array *>       p_arrays_out,
                          const hmap::UvTile              &region)
      {
        auto [pa_in, pa_mask] = unpack<2>(p_arrays_in);
        auto [pa_out]         = unpack<1>(p_arrays_out);

        *pa_out = *pa_in;

        // remap to [0, 1] as required by this filter
        hmap::remap(*pa_out, 0.f, 1.f, hmin, hmax);

        hmap::gpu::strata(*pa_out,
                          node.val<float>(A_ANGLE),
                          node.val<float>(A_SLOPE),
                          node.val<float>(A_GAMMA),
                          node.val<int>(A_SEED),
                          node.val<bool>(A_LINEAR_GAMMA),
                          node.val<float>(A_KZ),
                          node.val<int>(A_OCTAVES),
                          node.val<float>(A_LACUNARITY),
                          node.val<float>(A_GAMMA_NOISE_RATIO),
                          node.val<float>(A_NOISE_AMP),
                          node.val_wavenumber(A_NOISE_KW),
                          node.val<bool>(A_ENABLE_RIDGE_NOISE),
                          node.val_wavenumber(A_RIDGE_NOISE_KW),
                          node.val<float>(A_RIDGE_ANGLE_SHIFT),
                          node.val<float>(A_RIDGE_NOISE_AMP),
                          node.val<float>(A_RIDGE_CLAMP_VMIN),
                          node.val<float>(A_RIDGE_REMAP_VMIN),
                          node.val<bool>(A_APPLY_ELEVATION_MASK),
                          node.val<bool>(A_APPLY_RIDGE_MASK),
                          node.val<float>(A_MASK_GAMMA),
                          pa_mask,
                          region.uv_rect);
      },
      node.cfg().cm_gpu);

  p_out->sync_overlap_buffers();
  p_out->remap(hmin, hmax, node.cfg().cm_cpu);

  // post-process
  post_process_heightmap(node, *p_out, p_in);
}

} // namespace hesiod
