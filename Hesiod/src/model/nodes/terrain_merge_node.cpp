/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/blending.hpp"
#include "highmap/morphology.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/synthesis.hpp"
#include "highmap/transform/terrain_alignment.hpp"
#include "highmap/virtual_array/virtual_array.hpp"

#include "gnode/graph.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/boundary_types.hpp"
#include "hesiod/model/nodes/terrain_merge_node.hpp"

namespace hesiod
{

constexpr const char *P_OUT = "output";

constexpr const char *A_ALIGN_ENABLED = "align_enabled";
constexpr const char *A_ALIGN_MODE = "align_mode";
constexpr const char *A_ALIGN_HUBER_DELTA = "align_huber_delta";
constexpr const char *A_ALIGN_MAX_ITERATIONS = "align_max_iterations";
constexpr const char *A_ALIGN_COARSE_SIZE = "align_coarse_size";
constexpr const char *A_BLEND_MODE = "blend_mode";
constexpr const char *A_BLEND_PARAM = "blend_param";
constexpr const char *A_FILL_HOLES = "fill_holes";
constexpr const char *A_PATCH_RADIUS = "patch_radius";

TerrainMergeNode::TerrainMergeNode(const std::string         &label,
                                   std::weak_ptr<GraphConfig> config)
    : BaseNode(label, config)
{
}

void TerrainMergeNode::set_input(int                       index,
                                 const hmap::VirtualArray *p_va,
                                 const hmap::CoordFrame   *p_frame)
{
  if (index >= 0 && index < 4)
    this->input_slots[index] = {p_va, p_frame};
}

const std::array<TerrainMergeNode::InputSlot, 4> &TerrainMergeNode::get_input_slots()
    const
{
  return this->input_slots;
}

void setup_terrain_merge_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // --- Attributes
  node.set_current_category("Alignment");
  add_bool(node, A_ALIGN_ENABLED, "Enable Alignment", true);
  add_enum(node,
           A_ALIGN_MODE,
           "Alignment Mode",
           enum_mappings.terrain_align_mode_map,
           "Offset");
  add_float(node, A_ALIGN_HUBER_DELTA, "Huber Delta", 0.1f, 0.001f, 2.f);
  add_int(node, A_ALIGN_MAX_ITERATIONS, "Max Iterations", 10, 1, 100);
  add_int(node, A_ALIGN_COARSE_SIZE, "Coarse Size", 128, 32, 1024);

  node.set_current_category("Blending");
  add_enum(node,
           A_BLEND_MODE,
           "Blending Mode",
           enum_mappings.terrain_blend_mode_map,
           "Distance");
  add_float(node, A_BLEND_PARAM, "Blending Parameter", 0.2f, 0.f, 1.f);

  node.set_current_category("Post-process");
  add_bool(node, A_FILL_HOLES, "Fill Holes", false);
  add_float(node, A_PATCH_RADIUS, "Patch Radius", 0.1f, 0.005f, 0.25f);

  set_enabled_by(node,
                 A_ALIGN_ENABLED,
                 {A_ALIGN_MODE,
                  A_ALIGN_HUBER_DELTA,
                  A_ALIGN_MAX_ITERATIONS,
                  A_ALIGN_COARSE_SIZE});
  set_enabled_by(node, A_FILL_HOLES, {A_PATCH_RADIUS});
}

void compute_terrain_merge_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  auto *p_merge = dynamic_cast<TerrainMergeNode *>(&node);
  auto *p_out = node.get_value_ref<hmap::VirtualArray>(P_OUT);

  if (!p_merge)
    return;

  const auto *dst_frame = dynamic_cast<const hmap::CoordFrame *>(node.get_p_graph());

  if (!dst_frame)
    return;

  const bool  align_enabled = node.val<bool>(A_ALIGN_ENABLED);
  const auto  align_mode = node.val_enum<hmap::TerrainAlignMode>(A_ALIGN_MODE);
  const float align_huber_delta = node.val<float>(A_ALIGN_HUBER_DELTA);
  const int   align_max_iterations = node.val<int>(A_ALIGN_MAX_ITERATIONS);
  const int   align_coarse_size = node.val<int>(A_ALIGN_COARSE_SIZE);
  const auto  blend_mode = node.val_enum<hmap::TerrainBlendMode>(A_BLEND_MODE);
  const float blend_param = node.val<float>(A_BLEND_PARAM);

  // zero output before sequential accumulation
  hmap::for_each_tile(
      *p_out,
      [](hmap::Array &array, const hmap::UvTile &) { array = 0.f; },
      node.cfg().cm_cpu);

  bool has_base = false;

  for (const auto &slot : p_merge->get_input_slots())
  {
    if (!slot.p_va || !slot.p_frame)
      continue;

    if (!has_base)
    {
      hmap::blend_terrains(*p_out,
                           *dst_frame,
                           *slot.p_va,
                           *slot.p_frame,
                           hmap::TerrainBlendMode::TBM_ADD,
                           0.f,
                           node.cfg().cm_cpu);
      has_base = true;
    }
    else if (align_enabled)
    {
      hmap::VirtualArray aligned_upper(slot.p_va->shape,
                                       slot.p_va->tile_shape,
                                       slot.p_va->halo);
      hmap::for_each_tile(
          {slot.p_va},
          {&aligned_upper},
          [](std::vector<const hmap::Array *> p_in_arrays,
             std::vector<hmap::Array *>       p_out_arrays,
             const hmap::UvTile &) { *p_out_arrays[0] = *p_in_arrays[0]; },
          node.cfg().cm_cpu);

      hmap::align_terrains(*p_out,
                           *dst_frame,
                           aligned_upper,
                           *slot.p_frame,
                           align_mode,
                           align_huber_delta,
                           align_max_iterations,
                           align_coarse_size,
                           node.cfg().cm_cpu);

      hmap::blend_terrains(*p_out,
                           *dst_frame,
                           aligned_upper,
                           *slot.p_frame,
                           blend_mode,
                           blend_param,
                           node.cfg().cm_cpu);
    }
    else
    {
      hmap::blend_terrains(*p_out,
                           *dst_frame,
                           *slot.p_va,
                           *slot.p_frame,
                           blend_mode,
                           blend_param,
                           node.cfg().cm_cpu);
    }
  }

  if (node.val<bool>(A_FILL_HOLES))
  {
    hmap::VirtualArray mask(p_out->shape, p_out->tile_shape, p_out->halo);
    hmap::for_each_tile(
        mask,
        [](hmap::Array &array, const hmap::UvTile &) { array = 1.f; },
        node.cfg().cm_cpu);

    hmap::VirtualArray tmp_out(p_out->shape, p_out->tile_shape, p_out->halo);
    hmap::VirtualArray slot_mask(p_out->shape, p_out->tile_shape, p_out->halo);

    for (const auto &slot : p_merge->get_input_slots())
    {
      if (!slot.p_va || !slot.p_frame)
        continue;

      transfer_virtual_array(slot.p_va,
                             node.cfg(),
                             slot.p_frame,
                             tmp_out,
                             node.cfg(),
                             dst_frame,
                             &slot_mask);

      hmap::for_each_tile(
          {&slot_mask},
          {&mask},
          [](std::vector<const hmap::Array *> p_arrays_in,
             std::vector<hmap::Array *>       p_arrays_out,
             const hmap::UvTile &)
          {
            const hmap::Array *pa_slot = p_arrays_in[0];
            hmap::Array       *pa_mask = p_arrays_out[0];

            for (int k = 0; k < pa_mask->size(); ++k)
              pa_mask->vector[k] = std::min(pa_mask->vector[k], pa_slot->vector[k]);
          },
          node.cfg().cm_cpu);
    }

    p_out->sync_overlap_buffers();

    const int       iterations_max = int(p_out->shape.x);
    const int       patch_size = std::max(4, 2 * node.val_pixel_radius(A_PATCH_RADIUS));
    constexpr int   mask_dilation_radius = 2;
    constexpr float residual_tol = 1e-5f;
    constexpr float mask_min = 0.f;
    constexpr float mask_max = 1.f;
    constexpr int   downsampling_factor = 0;
    constexpr int   smoothing_iterations = 1;

    hmap::for_each_tile(
        {&mask},
        {p_out},
        [&](std::vector<const hmap::Array *> p_arrays_in,
            std::vector<hmap::Array *>       p_arrays_out,
            const hmap::UvTile              &region,
            hmap::ICommunicator             &comm)
        {
          const hmap::Array *pa_mask = p_arrays_in[0];
          hmap::Array       *pa_out = p_arrays_out[0];

          // reduce mask size to reduce discontinuities at the interface
          hmap::Array dilated_mask = hmap::gpu::morphological_operators(
              *pa_mask,
              mask_dilation_radius,
              hmap::MorphologyOperation::MO_DILATION,
              hmap::MinMaxKernel::DISK);

          hmap::gpu::fill_masked_holes(*pa_out,
                                       dilated_mask,
                                       iterations_max,
                                       residual_tol,
                                       mask_min,
                                       mask_max,
                                       patch_size,
                                       downsampling_factor,
                                       smoothing_iterations,
                                       region,
                                       comm);
        },
        node.cfg().cm_gpu);

    p_out->sync_overlap_buffers();
  }
}

} // namespace hesiod
