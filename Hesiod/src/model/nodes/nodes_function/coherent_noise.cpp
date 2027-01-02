/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/math/constants.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/primitives.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_DX    = "dx";
constexpr const char *P_DY    = "dy";
constexpr const char *P_CTRL  = "control";
constexpr const char *P_ANGLE = "angle";
constexpr const char *P_ENV   = "envelope";
constexpr const char *P_OUT   = "output";

constexpr const char *A_NOISE_TYPE     = "noise_type";
constexpr const char *A_KW             = "kw";
constexpr const char *A_SEED           = "seed";
constexpr const char *A_OCTAVES        = "octaves";
constexpr const char *A_WEIGHT         = "weight";
constexpr const char *A_PERSISTENCE    = "persistence";
constexpr const char *A_LACUNARITY     = "lacunarity";
constexpr const char *A_PERIODIC       = "periodic";
constexpr const char *A_K_SMOOTHING    = "k_smoothing";
constexpr const char *A_GRADIENT_SCALE = "gradient_scale";
constexpr const char *A_SLOPE_POWER    = "slope_power";
constexpr const char *A_OCTAVE_BLEND   = "octave_blend";
constexpr const char *A_BIAS_ANGLE     = "bias_angle";
constexpr const char *A_BIAS_STRENGTH  = "bias_strength";
constexpr const char *A_WARP0          = "warp0";
constexpr const char *A_DAMP0          = "damp0";
constexpr const char *A_WARP_SCALE     = "warp_scale";
constexpr const char *A_DAMP_SCALE     = "damp_scale";
constexpr const char *A_MU             = "mu";
constexpr const char *A_ANGLE          = "angle";
constexpr const char *A_STRETCH        = "stretch";
constexpr const char *A_STRETCH_DECAY  = "stretch_decay";

constexpr const char *G_FBM      = "FBM";
constexpr const char *G_SLOPE    = "Slope";
constexpr const char *G_RIDGED   = "Ridged";
constexpr const char *G_IQ       = "IQ";
constexpr const char *G_JORDAN   = "Jordan";
constexpr const char *G_PARBERRY = "Parberry";
constexpr const char *G_PINGPONG = "PingPong";
constexpr const char *G_SWISS    = "Swiss";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_coherent_noise_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DX);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DY);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_CTRL);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ANGLE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ENV);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  auto add_fbm_attributes = [&]()
  {
    node.set_current_category("FBM Layers");

    // clang-format off
    add_int(node, A_OCTAVES, "Octaves", 8, 0, 32);
    add_float(node, A_WEIGHT, "Weight", 0.7f, 0.f, 1.f);
    add_float(node, A_PERSISTENCE, "Persistence", 0.5f, 0.f, 1.f);
    add_float(node, A_LACUNARITY, "Lacunarity", 2.f, 0.01f, 4.f);
    // clang-format on
  };

  auto add_stretching_attributes = [&]()
  {
    node.set_current_category("Stretching");

    // clang-format off
    add_angle(node, A_ANGLE);
    add_float(node, A_STRETCH, "Stretch Factor", 1.f, 1.f, 10.f);
    add_float(node, A_STRETCH_DECAY, "Stretch Decay", 0.5f, 0.f, 1.f);
    // clang-format on
  };

  {
    node.set_current_group(G_FBM);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();
    add_bool(node, A_PERIODIC, "Periodic (tileable)", false);

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_SLOPE);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();

    // clang-format off
    node.set_current_category("Slope");
    add_float(node, A_GRADIENT_SCALE, "Gradient Scale", 0.2f, 0.f, 2.f);
    add_float(node, A_SLOPE_POWER, "Slope Power", 2.f, 0.1f, 8.f);
    add_float(node, A_OCTAVE_BLEND, "Octave Blend", 1.f, 0.f, 1.f);
    add_angle(node, A_BIAS_ANGLE, "Bias Angle", 0.f);
    add_float(node, A_BIAS_STRENGTH, "Bias Strength", 0.f, 0.f, 1.f);
    // clang-format on

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_RIDGED);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();
    add_float(node, A_K_SMOOTHING, "k_smoothing", 0.2f, 0.f, 1.f);

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_IQ);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();
    add_float(node, A_GRADIENT_SCALE, "gradient_scale", 0.05f, 0.01f, 0.1f);

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_JORDAN);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();

    node.set_current_category("Warp");

    add_float(node, A_WARP0, "warp0", 0.2f, 0.f, 1.f);
    add_float(node, A_DAMP0, "damp0", 1.f, 0.f, 1.f);
    add_float(node, A_WARP_SCALE, "warp_scale", 0.2f, 0.f, 1.f);
    add_float(node, A_DAMP_SCALE, "damp_scale", 1.f, 0.f, 1.f);

    // clang-format on

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_PARBERRY);

    // clang-format off
    node.set_current_category("Noise");

    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();
    add_float(node, A_MU, "mu", 1.02f, 1.f, 1.2f);

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_PINGPONG);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  {
    node.set_current_group(G_SWISS);

    // clang-format off
    node.set_current_category("Noise");

    add_enum(node, A_NOISE_TYPE, "Type", enum_mappings.noise_type_map_fbm);
    add_wavenumber(node, A_KW, "Spatial Frequency");
    add_seed(node, A_SEED, "Seed");
    // clang-format on

    add_fbm_attributes();
    add_float(node, A_WARP_SCALE, "warp_scale", 0.1f, 0.f, 0.5f);

    add_stretching_attributes();

    setup_post_process_heightmap_attributes(
        node,
        {.add_mix = false, .remap_active_state = true});
  }

  // Reset active group to first
  node.set_current_group(G_FBM);
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_coherent_noise_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  auto *p_dx    = node.get_value_ref<hmap::VirtualArray>(P_DX);
  auto *p_dy    = node.get_value_ref<hmap::VirtualArray>(P_DY);
  auto *p_ctrl  = node.get_value_ref<hmap::VirtualArray>(P_CTRL);
  auto *p_angle = node.get_value_ref<hmap::VirtualArray>(P_ANGLE);
  auto *p_env   = node.get_value_ref<hmap::VirtualArray>(P_ENV);
  auto *p_out   = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  // --- Current group

  const std::optional<std::string> current_group_name = node.get_meta_group()
                                                            .current_container_name();

  if (!current_group_name)
  {
    Logger::log()->error("compute_coherent_noise_node: no group selected");
    return;
  }

  const std::string current_group = *current_group_name;

  Logger::log()->trace("compute_coherent_noise_node: current_group {}", current_group);

  // --- Common parameters

  const auto kw            = node.val_wavenumber(A_KW);
  const auto seed          = node.val<int>(A_SEED);
  const auto octaves       = node.val<int>(A_OCTAVES);
  const auto weight        = node.val<float>(A_WEIGHT);
  const auto persistence   = node.val<float>(A_PERSISTENCE);
  const auto lacunarity    = node.val<float>(A_LACUNARITY);
  const auto angle         = node.val<float>(A_ANGLE);
  const auto stretch       = node.val<float>(A_STRETCH);
  const auto stretch_decay = node.val<float>(A_STRETCH_DECAY);

  // --- Compute

  if (current_group == G_FBM)
  {
    const auto noise_type = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto periodic   = node.val<bool>(A_PERIODIC);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          // When periodic, snap kw to integer cells so the lattice wrap
          // aligns with the noise frequency and the result tiles
          // seamlessly.

          glm::vec2  kw_local = kw;
          glm::ivec2 period(0, 0);

          if (periodic)
          {
            kw_local = glm::vec2(float(int(kw_local.x + 0.5f)),
                                 float(int(kw_local.y + 0.5f)));

            period = glm::ivec2(int(kw_local.x), int(kw_local.y));
          }

          *pa_out = hmap::gpu::noise_fbm(noise_type,
                                         region.shape,
                                         kw_local,
                                         seed,
                                         octaves,
                                         weight,
                                         persistence,
                                         lacunarity,
                                         pa_ctrl,
                                         pa_dx,
                                         pa_dy,
                                         region.uv_rect,
                                         period,
                                         angle,
                                         stretch,
                                         stretch_decay,
                                         pa_angle_deg);
        },
        node.cfg().cm_gpu);
  }
  else if (current_group == G_SLOPE)
  {
    const auto noise_type     = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto gradient_scale = node.val<float>(A_GRADIENT_SCALE);
    const auto slope_power    = node.val<float>(A_SLOPE_POWER);
    const auto octave_blend   = node.val<float>(A_OCTAVE_BLEND);
    const auto bias_angle     = node.val<float>(A_BIAS_ANGLE);
    const auto bias_strength  = node.val<float>(A_BIAS_STRENGTH);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::gpu::noise_slope(noise_type,
                                           region.shape,
                                           kw,
                                           seed,
                                           octaves,
                                           weight,
                                           persistence,
                                           lacunarity,
                                           gradient_scale,
                                           slope_power,
                                           octave_blend,
                                           bias_angle,
                                           bias_strength,
                                           pa_ctrl,
                                           pa_dx,
                                           pa_dy,
                                           region.uv_rect,
                                           glm::ivec2(0, 0),
                                           angle,
                                           stretch,
                                           stretch_decay,
                                           pa_angle_deg);
        },
        node.cfg().cm_gpu);
  }
  else if (current_group == G_RIDGED)
  {
    const auto noise_type  = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto k_smoothing = node.val<float>(A_K_SMOOTHING);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_ridged(noise_type,
                                       region.shape,
                                       kw,
                                       seed,
                                       octaves,
                                       weight,
                                       persistence,
                                       lacunarity,
                                       k_smoothing,
                                       pa_ctrl,
                                       pa_dx,
                                       pa_dy,
                                       region.uv_rect,
                                       angle,
                                       stretch,
                                       stretch_decay,
                                       pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else if (current_group == G_IQ)
  {
    const auto noise_type     = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto gradient_scale = node.val<float>(A_GRADIENT_SCALE);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_iq(noise_type,
                                   region.shape,
                                   kw,
                                   seed,
                                   octaves,
                                   weight,
                                   persistence,
                                   lacunarity,
                                   gradient_scale,
                                   pa_ctrl,
                                   pa_dx,
                                   pa_dy,
                                   region.uv_rect,
                                   angle,
                                   stretch,
                                   stretch_decay,
                                   pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else if (current_group == G_JORDAN)
  {
    const auto noise_type = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto warp0      = node.val<float>(A_WARP0);
    const auto damp0      = node.val<float>(A_DAMP0);
    const auto warp_scale = node.val<float>(A_WARP_SCALE);
    const auto damp_scale = node.val<float>(A_DAMP_SCALE);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_jordan(noise_type,
                                       region.shape,
                                       kw,
                                       seed,
                                       octaves,
                                       weight,
                                       persistence,
                                       lacunarity,
                                       warp0,
                                       damp0,
                                       warp_scale,
                                       damp_scale,
                                       pa_ctrl,
                                       pa_dx,
                                       pa_dy,
                                       region.uv_rect,
                                       angle,
                                       stretch,
                                       stretch_decay,
                                       pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else if (current_group == G_PARBERRY)
  {
    const auto mu = node.val<float>(A_MU);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_parberry(region.shape,
                                         kw,
                                         seed,
                                         octaves,
                                         weight,
                                         persistence,
                                         lacunarity,
                                         mu,
                                         pa_ctrl,
                                         pa_dx,
                                         pa_dy,
                                         region.uv_rect,
                                         angle,
                                         stretch,
                                         stretch_decay,
                                         pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else if (current_group == G_PINGPONG)
  {
    const auto noise_type = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_pingpong(noise_type,
                                         region.shape,
                                         kw,
                                         seed,
                                         octaves,
                                         weight,
                                         persistence,
                                         lacunarity,
                                         pa_ctrl,
                                         pa_dx,
                                         pa_dy,
                                         region.uv_rect,
                                         angle,
                                         stretch,
                                         stretch_decay,
                                         pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else if (current_group == G_SWISS)
  {
    const auto noise_type = node.val_enum<hmap::NoiseType>(A_NOISE_TYPE);
    const auto warp_scale = node.val<float>(A_WARP_SCALE);

    hmap::for_each_tile(
        {p_dx, p_dy, p_ctrl, p_angle},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region)
        {
          auto [pa_dx, pa_dy, pa_ctrl, pa_angle] = unpack<4>(p_arrays_in);
          auto [pa_out]                          = unpack<1>(p_arrays_out);

          hmap::Array        angle_deg;
          const hmap::Array *pa_angle_deg = nullptr;

          if (pa_angle)
          {
            angle_deg    = (*pa_angle) * hmap::cte::rad_to_deg;
            pa_angle_deg = &angle_deg;
          }

          *pa_out = hmap::noise_swiss(noise_type,
                                      region.shape,
                                      kw,
                                      seed,
                                      octaves,
                                      weight,
                                      persistence,
                                      lacunarity,
                                      warp_scale,
                                      pa_ctrl,
                                      pa_dx,
                                      pa_dy,
                                      region.uv_rect,
                                      angle,
                                      stretch,
                                      stretch_decay,
                                      pa_angle_deg);
        },
        node.cfg().cm_cpu);
  }
  else
  {
    Logger::log()->error("compute_coherent_noise_node: group {} not implemented",
                         current_group);
  }

  // --- Post-process (common to all groups)

  post_apply_enveloppe(node, *p_out, p_env);
  post_process_heightmap(node, *p_out);
}

} // namespace hesiod
