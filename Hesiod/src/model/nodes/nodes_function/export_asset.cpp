/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/colorize.hpp"
#include "highmap/export.hpp"
#include "highmap/export/stream_asset.hpp"
#include "highmap/gradient.hpp"
#include "highmap/texture.hpp"
#include "highmap/transform.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"
#include <stdexcept>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/nodes/post_process.hpp"
#include "hesiod/model/utils.hpp"
#include "hesiod/profiling.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION  = "elevation";
constexpr const char *P_TEXTURE    = "texture";
constexpr const char *P_NORMAL_MAP = "normal map details";
constexpr const char *P_MASK       = "mask";

constexpr const char *A_FNAME             = "fname";
constexpr const char *A_PATTERN           = "pattern";
constexpr const char *A_AUTO_EXPORT       = "auto_export";
constexpr const char *A_EXPORT_FORMAT     = "export_format";
constexpr const char *A_MESH_TYPE         = "mesh_type";
constexpr const char *A_STREAM_EXPORT     = "stream_export";
constexpr const char *A_MAX_ERROR         = "max_error";
constexpr const char *A_ELEVATION_SCALING = "elevation_scaling";
constexpr const char *A_DETAIL_SCALING    = "detail_scaling";
constexpr const char *A_BLENDING_METHOD   = "blending_method";
constexpr const char *A_FIT_BOUNDARIES    = "fit_boundaries";
constexpr const char *A_FLIP_X            = "flip_x";
constexpr const char *A_FLIP_Y            = "flip_y";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_export_asset_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // ports
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<hmap::VirtualTexture>(gnode::PortType::IN, P_TEXTURE);
  node.add_port<hmap::VirtualTexture>(gnode::PortType::IN, P_NORMAL_MAP);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_MASK);

  // enums
  std::map<std::string, int> export_format_map;
  std::map<std::string, int> mesh_type_map;

  for (auto &[id, infos] : hmap::asset_export_format_as_string)
    export_format_map[infos[0]] = (int)id;

  for (auto &[id, infos] : hmap::mesh_type_as_string)
    mesh_type_map[infos] = (int)id;

  // attributes
  // clang-format off
  node.set_current_category("Filename");
  add_filename(node, A_FNAME, "Export File", std::filesystem::path("export"), "*", true);
  add_string(node, A_PATTERN, "Filename Pattern", "{FILENAME}.{EXT}");
  add_bool(node, A_AUTO_EXPORT, "Auto Export on Node Update", false);

  node.set_current_category("Mesh Parameters");
  add_enum(node, A_EXPORT_FORMAT, "Export Format:", export_format_map, "GL Transmission Format v. 2 (binary) - *.glb");
  add_enum(node, A_MESH_TYPE, "Mesh Type:", mesh_type_map, "triangles");
  add_bool(node, A_STREAM_EXPORT, "Stream Optimized GLB (No Mask)", false);
  add_float(node, A_MAX_ERROR, "Max Error", 5e-4f, 0.f, 0.01f);
  add_float(node, A_ELEVATION_SCALING, "Elevation Scale", 0.2f, 0.f, 1.f);
  add_bool(node, A_FIT_BOUNDARIES, "Fit Boundaries", false);
  add_bool(node, A_FLIP_X, "Flip-X", false);
  add_bool(node, A_FLIP_Y, "Flip-Y", false);

  node.set_current_category("Normal Map");
  add_float(node, A_DETAIL_SCALING, "Normal Map Scale", 1.f, 0.f, 4.f);
  add_enum(node, A_BLENDING_METHOD, "Blending Method:", hmap::normal_map_blending_method_as_string);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_export_asset_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs

  auto *p_elev  = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);
  auto *p_color = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);
  auto *p_nmap  = node.get_value_ref<hmap::VirtualTexture>(P_NORMAL_MAP);
  auto *p_mask  = node.get_value_ref<hmap::VirtualArray>(P_MASK);

  if (!p_elev)
    return;

  const bool auto_export = node.is_export_forced() || node.val<bool>(A_AUTO_EXPORT);
  if (!auto_export)
  {
    Logger::log()->trace("compute_export_asset_node: [{}]/[{}]: auto export is disabled",
                         node.get_node_type(),
                         node.get_id());
    return;
  }

  // --- Params

  // clang-format off
  auto       fpath           = node.val<std::filesystem::path>(A_FNAME);
  const auto pattern         = node.val<std::string>(A_PATTERN);
  const auto export_format   = node.val_enum<hmap::AssetExportFormat>(A_EXPORT_FORMAT);
  const auto mesh_type       = node.val_enum<hmap::MeshType>(A_MESH_TYPE);
  const auto max_error       = node.val<float>(A_MAX_ERROR);
  const auto elev_scale      = node.val<float>(A_ELEVATION_SCALING);
  const auto detail_scale    = node.val<float>(A_DETAIL_SCALING);
  const auto blending_method = node.val_enum<hmap::NormalMapBlendingMethod>(A_BLENDING_METHOD);
  const auto fit_boundaries  = node.val<bool>(A_FIT_BOUNDARIES);
  const auto flip_x          = node.val<bool>(A_FLIP_X);
  const auto flip_y          = node.val<bool>(A_FLIP_Y);
  // clang-format on

  // --- Resolve path using make_unique_filename

  std::unordered_map<std::string, std::string> replacements = get_standard_replacements(
      node,
      fpath);

  std::filesystem::path export_path = make_unique_filename(fpath.parent_path(),
                                                           pattern,
                                                           replacements);

  Logger::log()->trace("compute_export_asset_node: [{}]/[{}]: export path = {}",
                       node.get_node_type(),
                       node.get_id(),
                       export_path.string());

  const std::string fname = export_path.string();

  if (node.val<bool>(A_STREAM_EXPORT))
  {
    if (export_format != hmap::GLB2 || mesh_type != hmap::TRI_OPTIMIZED || p_mask)
      throw std::invalid_argument(
          "Streaming export requires optimized triangles, GLB2 format and no mask");

    HSD_PROFILE_ZONE("ExportAsset::streamed_export");
    node.add_exported_file(fname + ".glb");

    hmap::StreamAssetOptions options;
    options.epsilon         = max_error;
    options.elevation_scale = elev_scale;
    options.fit_boundaries  = fit_boundaries;
    options.flip_x          = flip_x;
    options.flip_y          = flip_y;
    const auto stats        = hmap::export_asset_streamed_bundle(*p_elev,
                                                          fname + ".glb",
                                                          p_color,
                                                          p_nmap,
                                                          options,
                                                          detail_scale,
                                                          blending_method);
    Logger::log()->debug("ExportAsset streamed: vertices={}, triangles={}, "
                         "sample_checks={}, max_height_error={}",
                         stats.vertices,
                         stats.triangles,
                         stats.samples_checked,
                         stats.max_surface_error);
    return;
  }

  // --- Convert elevation

  hmap::Array array = [&]
  {
    HSD_PROFILE_ZONE("ExportAsset::elevation_to_array");
    return p_elev->to_array(node.cfg().cm_cpu);
  }();
  if (flip_x)
    hmap::flip_lr(array);
  if (flip_y)
    hmap::flip_ud(array);

  // --- Export texture (optional)

  std::string texture_fname;

  if (p_color)
  {
    HSD_PROFILE_ZONE("ExportAsset::texture_export");
    texture_fname = fname + ".png";
    node.add_exported_file(texture_fname);
    hmap::Texture t = p_color->to_texture(p_color->shape, node.cfg().cm_cpu);
    if (flip_x)
      hmap::flip_lr(t);
    if (flip_y)
      hmap::flip_ud(t);
    t.to_png(texture_fname, CV_16U);
  }

  // --- Build normal map

  std::string nmap_fname = fname + "_nmap.png";
  node.add_exported_file(nmap_fname);

  // Only the written filename is needed during mesh serialization.
  {
    hmap::Texture nvec = [&]
    {
      HSD_PROFILE_ZONE("ExportAsset::normal_map");
      return hmap::normal_map(array);
    }();

    hmap::Array alpha(node.cfg().shape, 1.f);

    hmap::VirtualTexture normal_map(CONFIG_TEX(node));
    {
      HSD_PROFILE_ZONE("ExportAsset::normal_map_to_virtual");
      normal_map.from_arrays(
          {&nvec.channel(0), &nvec.channel(1), &nvec.channel(2), &alpha},
          node.cfg().cm_cpu);
    }

    // --- Blend detail normal map

    if (p_nmap)
    {
      HSD_PROFILE_ZONE("ExportAsset::blend_normal_map");
      hmap::Texture t_nmap = p_nmap->to_texture(p_nmap->shape, node.cfg().cm_cpu);
      if (flip_x)
        hmap::flip_lr(t_nmap);
      if (flip_y)
        hmap::flip_ud(t_nmap);
      hmap::VirtualTexture             flipped_nmap(CONFIG_TEX(node));
      std::vector<const hmap::Array *> nmap_ptrs;
      for (auto &c : t_nmap.channels)
        nmap_ptrs.push_back(&c);
      flipped_nmap.from_arrays(nmap_ptrs, node.cfg().cm_cpu);

      std::vector<const hmap::VirtualArray *> inputs;
      for (auto *p : normal_map.channels_ptr())
        inputs.push_back(p);
      for (auto *p : flipped_nmap.channels_ptr())
        inputs.push_back(p);

      hmap::for_each_tile(
          inputs,
          normal_map.channels_ptr(),
          [&](std::vector<const hmap::Array *> p_arrays_in,
              std::vector<hmap::Array *>       p_arrays_out,
              const hmap::UvTile &)
          {
            const size_t  n_ch = p_arrays_out.size();
            hmap::Texture tex_base;
            hmap::Texture tex_detail;
            tex_base.channels.reserve(n_ch);
            tex_detail.channels.reserve(n_ch);
            for (size_t ch = 0; ch < n_ch; ++ch)
            {
              tex_base.channels.push_back(*p_arrays_in[ch]);
              tex_detail.channels.push_back(*p_arrays_in[n_ch + ch]);
            }

            hmap::Texture tex_out = hmap::mix_normal_map(tex_base,
                                                         tex_detail,
                                                         detail_scale,
                                                         blending_method);

            for (size_t ch = 0; ch < n_ch && ch < tex_out.channels.size(); ++ch)
              *p_arrays_out[ch] = std::move(tex_out.channels[ch]);
          },
          node.cfg().cm_cpu);

      normal_map.sync_overlap_buffers();
    }

    {
      HSD_PROFILE_ZONE("ExportAsset::normal_map_write");
      normal_map.to_png(nmap_fname, node.cfg().cm_cpu, CV_16U);
    }
  }

  // --- Export asset

  node.add_exported_file(fname + "." +
                         hmap::asset_export_format_as_string.at(export_format).back());

  if (p_mask)
  {
    HSD_PROFILE_ZONE("ExportAsset::masked_export");
    hmap::Array mask = p_mask->to_array(node.cfg().cm_cpu);
    if (flip_x)
      hmap::flip_lr(mask);
    if (flip_y)
      hmap::flip_ud(mask);

    // with a mask, the optimized mesh is not available
    hmap::export_asset(fname,
                       array,
                       mask,
                       export_format,
                       elev_scale,
                       texture_fname,
                       nmap_fname,
                       fit_boundaries);
  }
  else
  {
    HSD_PROFILE_ZONE("ExportAsset::export");
    hmap::export_asset(fname,
                       array,
                       mesh_type,
                       export_format,
                       elev_scale,
                       texture_fname,
                       nmap_fname,
                       max_error,
                       fit_boundaries);
  }
}

} // namespace hesiod
