/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/filters.hpp"
#include "highmap/math.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/range.hpp"
#include "highmap/virtual_array/virtual_array.hpp"

#include "meta/metadata/keys.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_effects.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

void post_apply_enveloppe(BaseNode                 &node,
                          hmap::VirtualArray       &h,
                          const hmap::VirtualArray *p_env)
{
  Logger::log()->trace("post_apply_enveloppe: [{}]/[{}]",
                       node.get_node_type(),
                       node.get_id());

  if (!p_env)
    return;

  float hmin = h.min(node.cfg().cm_cpu);

  hmap::for_each_tile(
      {p_env},
      {&h},
      [hmin](std::vector<const hmap::Array *> p_arrays_in,
             std::vector<hmap::Array *>       p_arrays_out,
             const hmap::UvTile &)
      {
        auto [pa_env] = unpack<1>(p_arrays_in);
        auto [pa_out] = unpack<1>(p_arrays_out);

        *pa_out -= hmin;
        *pa_out *= *pa_env;
        *pa_out += hmin;
      },
      node.cfg().cm_cpu);
}

void post_apply_normalize_and_clip(BaseNode           &node,
                                   hmap::VirtualArray &h,
                                   float               multiplier,
                                   bool                smooth_transition,
                                   bool                range_01)
{
  Logger::log()->trace("post_apply_normalize_and_clip: [{}]/[{}]",
                       node.get_node_type(),
                       node.get_id());

  hmap::for_each_tile(
      {},
      {&h},
      [multiplier, smooth_transition, range_01](std::vector<const hmap::Array *>,
                                                std::vector<hmap::Array *> p_arrays_out,
                                                const hmap::UvTile &,
                                                hmap::ICommunicator &comm)
      {
        auto [pa_out] = unpack<1>(p_arrays_out);

        hmap::normalize_and_clip(*pa_out, multiplier, smooth_transition, range_01, comm);
      },
      node.cfg().cm_cpu);
}

void post_apply_saturate_percentile(BaseNode           &node,
                                    hmap::VirtualArray &h,
                                    float               satmin,
                                    float               satmax)
{
  if (satmin == 0.f && satmax == 1.f)
    return;

  glm::vec2 range_sat = h.range_percentile(satmin, satmax, node.cfg().cm_cpu);
  glm::vec2 range = h.range(node.cfg().cm_cpu);

  hmap::for_each_tile(
      {},
      {&h},
      [range, range_sat](std::vector<const hmap::Array *>,
                         std::vector<hmap::Array *> p_arrays_out,
                         const hmap::UvTile &)
      {
        auto [pa_h] = unpack<1>(p_arrays_out);

        float k_smoothing = 0.1f * (range_sat.y - range_sat.x);

        hmap::saturate(*pa_h, range_sat.x, range_sat.y, range.x, range.y, k_smoothing);
      },
      node.cfg().cm_cpu);
}

void post_process_heightmap(BaseNode                 &node,
                            hmap::VirtualArray       &h,
                            const hmap::VirtualArray *p_in)
{
  Logger::log()->trace("post_process_heightmap: [{}]/[{}]",
                       node.get_node_type(),
                       node.get_id());

  // mix
  if (p_in)
  {
    // mix
    float      k = 0.1f; // TODO hardcoded?
    int        ir = 0;
    const auto method = node.val_enum<BlendingMethod>(post_keys::MIX_METHOD);
    blend_heightmaps(node, h, *p_in, h, method, k, ir);

    // lerp between input and output
    float t = node.val<float>(post_keys::MIX);

    hmap::for_each_tile(
        {p_in},
        {&h},
        [t](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile &)
        {
          auto [pa_in] = unpack<1>(p_arrays_in);
          auto [pa_out] = unpack<1>(p_arrays_out);

          *pa_out = hmap::lerp(*pa_in, *pa_out, t);
        },
        node.cfg().cm_cpu);
  }

  // inverse
  if (node.val<bool>(post_keys::INVERSE))
    h.inverse(node.cfg().cm_cpu);

  // gamma
  float post_gamma = node.val<float>(post_keys::GAMMA);

  if (post_gamma != 1.f)
  {
    float hmin = h.min(node.cfg().cm_cpu);
    float hmax = h.max(node.cfg().cm_cpu);
    h.remap(0.f, 1.f, hmin, hmax, node.cfg().cm_cpu);

    hmap::for_each_tile(
        {},
        {&h},
        [post_gamma](std::vector<const hmap::Array *>,
                     std::vector<hmap::Array *> p_arrays_out,
                     const hmap::UvTile &)
        {
          auto [pa] = unpack<1>(p_arrays_out);
          hmap::gamma_correction(*pa, post_gamma);
        },
        node.cfg().cm_cpu);

    h.remap(hmin, hmax, 0.f, 1.f, node.cfg().cm_cpu);
  }

  // gain
  float post_gain = node.val<float>(post_keys::GAIN);

  if (post_gain != 1.f)
  {
    float hmin = h.min(node.cfg().cm_cpu);
    float hmax = h.max(node.cfg().cm_cpu);
    h.remap(0.f, 1.f, hmin, hmax, node.cfg().cm_cpu);

    hmap::for_each_tile(
        {},
        {&h},
        [post_gain](std::vector<const hmap::Array *>,
                    std::vector<hmap::Array *> p_arrays_out,
                    const hmap::UvTile &)
        {
          auto [pa] = unpack<1>(p_arrays_out);
          hmap::gain(*pa, post_gain);
        },
        node.cfg().cm_cpu);

    h.remap(hmin, hmax, 0.f, 1.f, node.cfg().cm_cpu);
  }

  // smoothing
  const int ir = (int)(node.val<float>(post_keys::SMOOTHING_RADIUS) * h.shape.x);

  if (ir)
  {
    hmap::for_each_tile(
        {},
        {&h},
        [&ir](std::vector<const hmap::Array *>,
              std::vector<hmap::Array *> p_arrays_out,
              const hmap::UvTile &)
        {
          auto [pa_out] = unpack<1>(p_arrays_out);
          return hmap::gpu::smooth_cpulse(*pa_out, ir);
        },
        node.cfg().cm_gpu);

    h.sync_overlap_buffers();
  }

  // remap
  if (node.state_val<bool>(post_keys::REMAP, meta::keys::state::active))
  {
    glm::vec2 range = node.val<glm::vec2>(post_keys::REMAP);

    h.remap(range.x, range.y, node.cfg().cm_cpu);
  }

  // saturate
  if (node.state_val<bool>(post_keys::SATURATE, meta::keys::state::active))
  {
    float     hmin = h.min(node.cfg().cm_cpu);
    float     hmax = h.max(node.cfg().cm_cpu);
    glm::vec2 range = node.val<glm::vec2>(post_keys::SATURATE);

    hmap::for_each_tile(
        {},
        {&h},
        [&](std::vector<const hmap::Array *>,
            std::vector<hmap::Array *> p_arrays_out,
            const hmap::UvTile &)
        {
          auto [pa_out] = unpack<1>(p_arrays_out);

          float k = 0.1f; // TODO hardcoded?

          hmap::saturate(*pa_out, range.x, range.y, hmin, hmax, k);
        },
        node.cfg().cm_cpu);
  }
}

void setup_post_process_heightmap_attributes(BaseNode                   &node,
                                             PostProcessHeightmapOptions options)
{
  Logger::log()->trace("setup_post_process_heightmap_attributes: [{}]/[{}]",
                       node.get_node_type(),
                       node.get_id());

  node.set_current_category("Post-Processing");

  // The slider-driven effects carry the same `state.active` the two ranges
  // already have, so the properties panel can keep one in the output chain
  // while it still sits on its neutral value. Declared here rather than on
  // first use: an undo snapshot only restores the state keys it contains.
  const auto declare_stage = [](meta::AbstractAttribute &attr)
  { attr.state().try_add(meta::keys::state::active, false); };

  // The two ranges are switched on and off by the chain as well, so their rows
  // go without the On/Off toggle a range row has of its own.
  const auto declare_range_stage = [](meta::Attribute<glm::vec2> &attr)
  { attr.metadata().try_add(std::string(meta::keys::ui::show_toggle), false); };

  // clang-format off
  if (options.add_mix)
  {
    add_enum(node, post_keys::MIX_METHOD, "Mix Method", enum_mappings.blending_method_map, "replace");
    declare_stage(add_float(node, post_keys::MIX, "Mix Factor", 1.f, 0.f, 1.f));
  }

  add_bool(node, post_keys::INVERSE, "Invert Output", false);
  declare_stage(add_float(node, post_keys::GAMMA, "Gamma", 1.f, 0.01f, 4.f));
  declare_stage(add_float(node, post_keys::GAIN, "Gain", 1.f, 0.01f, 4.f));
  declare_stage(add_float(node, post_keys::SMOOTHING_RADIUS, "Smoothing Radius", 0.f, 0.f, 0.05f));
  declare_range_stage(add_range(node, post_keys::REMAP, "Remap Range", {0.f, 1.f}, -1.f, 2.f, options.remap_active_state));
  declare_range_stage(add_range(node, post_keys::SATURATE, "Saturation Range", {0.f, 1.f}, -1.f, 2.f, false));
  // clang-format on
}

const hmap::VirtualArray *NormalizeDuringProcessingContext::begin(
    BaseNode                 &node,
    const hmap::VirtualArray *p_in)
{
  if (!p_in || !node.val<bool>("normalize_during_processing"))
    return p_in;

  min_val = p_in->min(node.cfg().cm_cpu);
  max_val = p_in->max(node.cfg().cm_cpu);

  if (max_val - min_val <= 0.f)
    return p_in;

  active = true;
  normalized_in = hmap::VirtualArray(CONFIG(node));
  normalized_in.copy_from(*p_in, node.cfg().cm_cpu);
  normalized_in.remap(0.f, 1.f, node.cfg().cm_cpu);

  return &normalized_in;
}

void NormalizeDuringProcessingContext::end(BaseNode &node, hmap::VirtualArray &out) const
{
  if (!active)
    return;

  float range = max_val - min_val;

  hmap::for_each_tile(
      {},
      {&out},
      [&](std::vector<const hmap::Array *>,
          std::vector<hmap::Array *> p_arrays_out,
          const hmap::UvTile &)
      {
        auto [pa_out] = unpack<1>(p_arrays_out);
        *pa_out = min_val + (*pa_out) * range;
      },
      node.cfg().cm_cpu);
}

void setup_normalize_during_processing_attribute(BaseNode &node)
{
  add_bool(node, "normalize_during_processing", "Normalize During Processing", false);
}

} // namespace hesiod
