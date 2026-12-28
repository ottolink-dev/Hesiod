/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "gnode/graph.hpp"

#include "highmap/colorize.hpp"
#include "highmap/gradient.hpp"
#include "highmap/range.hpp"
#include "highmap/texture.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/biome_texture_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_ELEVATION = "elevation";
constexpr const char *P_BIOME_FIELD = "biome_field";
constexpr const char *P_NOISE = "noise";
constexpr const char *P_DRIVER = "driver";
constexpr const char *P_TEXTURE = "texture";

constexpr const char *A_OVERRIDES_JSON = "overrides_json";
constexpr const char *A_BLEND_MODE = "blend_mode";
constexpr const char *A_SHARPNESS = "sharpness";
constexpr const char *A_EDGE_BREAKUP = "edge_breakup";
constexpr const char *A_HEIGHT_CONTRAST = "height_contrast";
constexpr const char *A_ENABLE_SHADE = "enable_shading";
constexpr const char *A_SHADE_RADIUS = "shade_radius";
constexpr const char *A_SHADE_STRENGTH = "shade_strength";

namespace
{

enum BiomeBlendMode : int
{
  BBM_LINEAR = 0,
  BBM_SQRT_AVG = 1,
  BBM_HEIGHT_AWARE = 2,
};

const std::map<std::string, int> biome_blend_mode_map = {
    {"Linear", BBM_LINEAR},
    {"Square Averaged", BBM_SQRT_AVG},
    {"Height-Aware", BBM_HEIGHT_AWARE},
};

constexpr const char *OVERRIDE_PORT_PREFIX = "tex_";

float wrap01(float v)
{
  v = std::fmod(v, 1.0f);
  return v < 0.0f ? v + 1.0f : v;
}

glm::vec3 sample_texture_bilinear(const hmap::Texture &tex, float u, float v)
{
  if (tex.shape.x <= 0 || tex.shape.y <= 0 || tex.channels.size() < 3)
    return {0.5f, 0.5f, 0.5f};

  const float fx = wrap01(u) * static_cast<float>(tex.shape.x - 1);
  const float fy = wrap01(v) * static_cast<float>(tex.shape.y - 1);

  const int   x0 = static_cast<int>(std::floor(fx));
  const int   y0 = static_cast<int>(std::floor(fy));
  const int   x1 = std::min(x0 + 1, tex.shape.x - 1);
  const int   y1 = std::min(y0 + 1, tex.shape.y - 1);
  const float tx = fx - static_cast<float>(x0);
  const float ty = fy - static_cast<float>(y0);

  glm::vec3 out(0.0f);
  for (int c = 0; c < 3; ++c)
  {
    const hmap::Array &ch = tex.channels[c];
    const float        v00 = ch(x0, y0);
    const float        v10 = ch(x1, y0);
    const float        v01 = ch(x0, y1);
    const float        v11 = ch(x1, y1);
    const float        v0 = v00 + tx * (v10 - v00);
    const float        v1 = v01 + tx * (v11 - v01);
    out[c] = v0 + ty * (v1 - v0);
  }

  return out;
}

// deterministic 2D cell hash in [0, 1) for seamless stochastic/quilt sampling
glm::vec2 hash22(int ix, int iy)
{
  uint32_t h1 = static_cast<uint32_t>(ix * 374761393 + iy * 668265263);
  h1 = (h1 ^ (h1 >> 13)) * 1274126177u;
  uint32_t h2 = static_cast<uint32_t>(ix * 1274126177 + iy * 374761393 + 1013904223);
  h2 = (h2 ^ (h2 >> 13)) * 668265263u;
  return {static_cast<float>(h1 & 0xFFFFu) / 65536.0f,
          static_cast<float>(h2 & 0xFFFFu) / 65536.0f};
}

glm::vec3 sample_texture_styled(const hmap::Texture     &tex,
                                float                    world_u,
                                float                    world_v,
                                const BiomeSurfaceStyle &style)
{
  const float rad = style.rotation_deg * (3.14159265358979323846f / 180.0f);
  const float ca = std::cos(rad);
  const float sa = std::sin(rad);

  const float ru = ca * (world_u - 0.5f) - sa * (world_v - 0.5f) + 0.5f;
  const float rv = sa * (world_u - 0.5f) + ca * (world_v - 0.5f) + 0.5f;

  glm::vec3 col(0.5f);

  if (style.texture_mapping == BiomeTextureMapping::STRETCH)
  {
    col = sample_texture_bilinear(tex,
                                  std::clamp(ru, 0.0f, 1.0f),
                                  std::clamp(rv, 0.0f, 1.0f));
  }
  else if (style.texture_mapping == BiomeTextureMapping::QUILT)
  {
    const float su = ru * style.uv_scale;
    const float sv = rv * style.uv_scale;
    const int   cx = static_cast<int>(std::floor(su));
    const int   cy = static_cast<int>(std::floor(sv));
    const float fu = su - static_cast<float>(cx);
    const float fv = sv - static_cast<float>(cy);

    // smoothstep blend across 2x2 stochastic cells to eliminate tiling seams
    const float bx = fu * fu * (3.0f - 2.0f * fu);
    const float by = fv * fv * (3.0f - 2.0f * fv);

    auto sample_cell = [&](int ox, int oy) -> glm::vec3
    {
      const glm::vec2 off = hash22(cx + ox, cy + oy);
      return sample_texture_bilinear(tex, su + off.x, sv + off.y);
    };

    const glm::vec3 c00 = sample_cell(0, 0);
    const glm::vec3 c10 = sample_cell(1, 0);
    const glm::vec3 c01 = sample_cell(0, 1);
    const glm::vec3 c11 = sample_cell(1, 1);

    const glm::vec3 c0 = c00 + bx * (c10 - c00);
    const glm::vec3 c1 = c01 + bx * (c11 - c01);
    col = c0 + by * (c1 - c0);
  }
  else
  {
    col = sample_texture_bilinear(tex, ru * style.uv_scale, rv * style.uv_scale);
  }

  return glm::clamp(col * style.tint, glm::vec3(0.0f), glm::vec3(1.0f));
}

glm::vec3 eval_palette_pixel(const hmap::BiomeColors &c, float z_norm, float slope_norm)
{
  const float dry_t = std::clamp((z_norm - 0.25f) * 1.6f, 0.0f, 1.0f);
  glm::vec3   col = c.base + dry_t * (c.dry - c.base);

  const float cliff_t = std::clamp((slope_norm - 0.25f) * 2.5f, 0.0f, 1.0f);
  col = col + cliff_t * (c.cliff - col);

  const float cover_t = std::clamp((z_norm - 0.78f) * 4.5f, 0.0f, 1.0f) *
                        (1.0f - 0.65f * cliff_t);
  col = col + cover_t * (c.cover - col);

  return glm::clamp(col, glm::vec3(0.0f), glm::vec3(1.0f));
}

} // namespace

// -----------------------------------------------------------------------------
// Override JSON helpers
// -----------------------------------------------------------------------------

std::string biome_override_port_name(const std::string &biome_id)
{
  std::string out = OVERRIDE_PORT_PREFIX;
  for (unsigned char ch : biome_id)
  {
    if (std::isalnum(ch) || ch == '_')
      out.push_back(static_cast<char>(std::tolower(ch)));
    else
      out.push_back('_');
  }
  return out;
}

std::string biome_texture_overrides_to_string(const BiomeTextureOverridesData &data)
{
  nlohmann::json ov_json = nlohmann::json::object();

  for (const auto &[id, ov] : data.overrides)
  {
    ov_json[id] = {
        {"use_override", ov.use_override},
        {"expose_port", ov.expose_port},
        {"surface", biome_surface_style_to_json(ov.surface)},
    };
  }

  nlohmann::json root = {
      {"overrides", ov_json},
      {"solo_biome_id", data.solo_biome_id},
  };

  return root.dump();
}

BiomeTextureOverridesData biome_texture_overrides_from_string(const std::string &str)
{
  BiomeTextureOverridesData data;
  if (str.empty())
    return data;

  try
  {
    nlohmann::json root = nlohmann::json::parse(str);
    if (!root.is_object())
      return data;

    data.solo_biome_id = root.value("solo_biome_id", std::string{});

    if (root.contains("overrides") && root["overrides"].is_object())
    {
      for (const auto &[id, ov_j] : root["overrides"].items())
      {
        if (!ov_j.is_object())
          continue;

        BiomeTextureOverride ov;
        ov.use_override = ov_j.value("use_override", false);
        ov.expose_port = ov_j.value("expose_port", false);
        if (ov_j.contains("surface"))
          biome_surface_style_from_json(ov_j["surface"], ov.surface);

        data.overrides[id] = std::move(ov);
      }
    }
  }
  catch (const std::exception &e)
  {
    Logger::log()->warn("biome_texture_overrides_from_string: parse error: {}", e.what());
  }

  return data;
}

// -----------------------------------------------------------------------------
// BiomeTextureNode
// -----------------------------------------------------------------------------

BiomeTextureNode::BiomeTextureNode(const std::string         &label,
                                   std::weak_ptr<GraphConfig> config)
    : BaseNode(label, config)
{
}

void BiomeTextureNode::json_from(nlohmann::json const &json)
{
  BaseNode::json_from(json);
  this->sync_override_ports();
}

void BiomeTextureNode::on_settings_changed() { this->sync_override_ports(); }

void BiomeTextureNode::sync_override_ports()
{
  const BiomeTextureOverridesData ov_data = biome_texture_overrides_from_string(
      this->val<std::string>(A_OVERRIDES_JSON));

  std::set<std::string> desired_ports;
  for (const auto &[id, ov] : ov_data.overrides)
  {
    if (ov.expose_port && !id.empty())
      desired_ports.insert(biome_override_port_name(id));
  }

  bool changed = false;

  // remove stale dynamic tex_* ports no longer exposed
  std::vector<std::string> to_remove;
  for (int k = 0; k < this->get_nports(); ++k)
  {
    const std::string label = this->get_port_label(k);
    if (label.rfind(OVERRIDE_PORT_PREFIX, 0) == 0 &&
        desired_ports.find(label) == desired_ports.end())
    {
      to_remove.push_back(label);
    }
  }

  if (!to_remove.empty())
  {
    if (gnode::Graph *g = this->get_p_graph())
    {
      std::vector<gnode::Link> links_to_remove;
      for (const auto &l : g->get_links())
      {
        if (l.to == this->get_id() &&
            std::find(to_remove.begin(),
                      to_remove.end(),
                      this->get_port_label(l.port_to)) != to_remove.end())
        {
          links_to_remove.push_back(l);
        }
      }
      for (const auto &l : links_to_remove)
        g->remove_link(l.from, l.port_from, l.to, l.port_to);
    }

    for (const auto &port_name : to_remove)
    {
      if (this->has_port(port_name))
      {
        this->remove_port(port_name);
        changed = true;
      }
    }
  }

  // add newly exposed dynamic VirtualTexture input ports
  for (const auto &port_name : desired_ports)
  {
    if (!this->has_port(port_name))
    {
      this->add_port<hmap::VirtualTexture>(gnode::PortType::IN, port_name);
      changed = true;
    }
  }

  if (changed && this->ports_updated)
    this->ports_updated();
}

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_biome_texture_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ELEVATION);
  node.add_port<VirtualBiomeField>(gnode::PortType::IN, P_BIOME_FIELD);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DRIVER);
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_TEXTURE, CONFIG_TEX(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Biome Overrides");
  add_string(node, A_OVERRIDES_JSON, "Overrides Data", "{}", false);

  node.set_current_category("Blending");
  add_enum(node, A_BLEND_MODE, "Blend Mode", biome_blend_mode_map, "Height-Aware");
  add_float(node, A_SHARPNESS, "Transition Sharpness", 1.0f, 0.1f, 10.0f);
  add_float(node, A_EDGE_BREAKUP, "Edge Breakup", 0.0f, 0.0f, 1.0f);
  add_float(node, A_HEIGHT_CONTRAST, "Height Contrast", 0.5f, 0.05f, 2.0f);

  node.set_current_category("Shading");
  add_bool(node, A_ENABLE_SHADE, "Enable Shading", true);
  add_float(node, A_SHADE_RADIUS, "Radius", 0.05f, 0.001f, 0.2f);
  add_float(node, A_SHADE_STRENGTH, "Strength", 1.0f, 0.0f, 4.0f);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_biome_texture_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_z = node.get_value_ref<hmap::VirtualArray>(P_ELEVATION);
  const auto *p_bf = node.get_value_ref<VirtualBiomeField>(P_BIOME_FIELD);
  const auto *p_noise = node.get_value_ref<hmap::VirtualArray>(P_NOISE);
  const auto *p_driver = node.get_value_ref<hmap::VirtualArray>(P_DRIVER);
  auto       *p_tex = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);

  if (!p_z || !p_bf || p_bf->empty() || !p_tex)
    return;

  // --- Parameters

  const auto  blend_mode = node.val_enum<BiomeBlendMode>(A_BLEND_MODE);
  const float sharpness = std::max(0.05f, node.val<float>(A_SHARPNESS));
  const float edge_breakup = node.val<float>(A_EDGE_BREAKUP);
  const float height_contrast = std::max(0.02f, node.val<float>(A_HEIGHT_CONTRAST));
  const bool  enable_shading = node.val<bool>(A_ENABLE_SHADE);

  const BiomeTextureOverridesData ov_data = biome_texture_overrides_from_string(
      node.val<std::string>(A_OVERRIDES_JSON));

  const size_t n_biomes = p_bf->biome_count();

  // resolve per-biome effective style & optional external VirtualTexture port
  struct ResolvedLayer
  {
    BiomeSurfaceStyle           style;
    const hmap::VirtualTexture *ext_tex = nullptr;
    hmap::Texture               loaded_image;
    bool                        has_image = false;
    std::vector<float>          grad_pos;
    std::vector<glm::vec3>      grad_cols;
  };

  std::vector<ResolvedLayer> layers(n_biomes);
  int                        solo_index = -1;

  for (size_t k = 0; k < n_biomes; ++k)
  {
    const auto &entry = p_bf->entries[k];
    auto       &layer = layers[k];
    layer.style = entry.surface;

    if (!ov_data.solo_biome_id.empty() && entry.id == ov_data.solo_biome_id)
      solo_index = static_cast<int>(k);

    auto it = ov_data.overrides.find(entry.id);
    if (it != ov_data.overrides.end())
    {
      if (it->second.use_override)
        layer.style = it->second.surface;

      if (it->second.expose_port)
      {
        const std::string pname = biome_override_port_name(entry.id);
        if (node.has_port(pname))
          layer.ext_tex = node.get_value_ref<hmap::VirtualTexture>(pname);
      }
    }

    if (!layer.ext_tex && layer.style.mode == BiomeSurfaceMode::TEXTURE &&
        !layer.style.image_path.empty())
    {
      std::ifstream f(layer.style.image_path);
      if (f.good())
      {
        hmap::Texture img(layer.style.image_path, true);
        if (img.shape.x > 0 && img.shape.y > 0 && img.channels.size() >= 3)
        {
          layer.loaded_image = std::move(img);
          layer.has_image = true;
        }
      }
    }

    if (!layer.ext_tex && layer.style.mode == BiomeSurfaceMode::GRADIENT)
    {
      const auto stops = layer.style.gradient_stops.empty()
                             ? make_default_gradient_stops(entry.biome.colors)
                             : layer.style.gradient_stops;
      layer.grad_pos.reserve(stops.size());
      layer.grad_cols.reserve(stops.size());
      for (const auto &s : stops)
      {
        layer.grad_pos.push_back(s.position);
        layer.grad_cols.push_back(s.color);
      }
    }
  }

  // --- Global ranges for seamless gradient mapping

  const float z_min = p_z->min(node.cfg().cm_cpu);
  const float z_max = p_z->max(node.cfg().cm_cpu);
  const float z_span = std::max(z_max - z_min, 1e-6f);

  float d_min = z_min;
  float d_max = z_max;
  if (p_driver)
  {
    d_min = p_driver->min(node.cfg().cm_cpu);
    d_max = p_driver->max(node.cfg().cm_cpu);
  }

  // --- Assemble tiled inputs: [z, noise, driver, weights[0..K-1], ext_tex_rgb...]

  std::vector<const hmap::VirtualArray *> in_ptrs = {p_z, p_noise, p_driver};
  const size_t                            weights_offset = in_ptrs.size();

  for (const auto *w : p_bf->weight_ptrs())
    in_ptrs.push_back(w);

  std::vector<int> ext_rgb_offset(n_biomes, -1);
  for (size_t k = 0; k < n_biomes; ++k)
  {
    if (layers[k].ext_tex && layers[k].ext_tex->channels() >= 3)
    {
      ext_rgb_offset[k] = static_cast<int>(in_ptrs.size());
      in_ptrs.push_back(&layers[k].ext_tex->channel(0));
      in_ptrs.push_back(&layers[k].ext_tex->channel(1));
      in_ptrs.push_back(&layers[k].ext_tex->channel(2));
    }
  }

  // --- Compute tiles

  hmap::for_each_tile(
      in_ptrs,
      p_tex->channels_ptr(),
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region)
      {
        const hmap::Array *pa_z = p_arrays_in[0];
        const hmap::Array *pa_noise = p_arrays_in[1];
        const hmap::Array *pa_driver = p_arrays_in[2];

        if (!pa_z)
          return;

        const glm::ivec2 shape = pa_z->shape;

        // tile culling: determine which biomes are active on this tile
        std::vector<size_t> active_biomes;
        active_biomes.reserve(n_biomes);

        if (solo_index >= 0)
        {
          active_biomes.push_back(static_cast<size_t>(solo_index));
        }
        else
        {
          for (size_t k = 0; k < n_biomes; ++k)
          {
            const hmap::Array *pa_w = p_arrays_in[weights_offset + k];
            if (pa_w && pa_w->max() > 1e-4f)
              active_biomes.push_back(k);
          }
          if (active_biomes.empty())
            active_biomes.push_back(0);
        }

        // compute slope lazily only if an active biome needs it
        bool need_slope = false;
        for (size_t k : active_biomes)
        {
          if (!layers[k].ext_tex &&
              (layers[k].style.mode == BiomeSurfaceMode::PALETTE ||
               (layers[k].style.mode == BiomeSurfaceMode::GRADIENT &&
                layers[k].style.gradient_driver == BiomeGradientDriver::SLOPE)))
          {
            need_slope = true;
            break;
          }
        }

        hmap::Array slope_arr;
        float       slope_max = 1.0f;
        if (need_slope)
        {
          slope_arr = hmap::gradient_norm(*pa_z);
          slope_max = std::max(slope_arr.max(), 1e-6f);
        }

        // evaluate active biome layers on this tile
        std::vector<hmap::Texture> layer_rgb(active_biomes.size());

        for (size_t a = 0; a < active_biomes.size(); ++a)
        {
          const size_t k = active_biomes[a];
          const auto  &layer = layers[k];
          const auto  &entry = p_bf->entries[k];

          if (ext_rgb_offset[k] >= 0)
          {
            const size_t off = static_cast<size_t>(ext_rgb_offset[k]);
            layer_rgb[a] = hmap::Texture(*p_arrays_in[off + 0],
                                         *p_arrays_in[off + 1],
                                         *p_arrays_in[off + 2]);
          }
          else if (layer.style.mode == BiomeSurfaceMode::GRADIENT)
          {
            const hmap::Array *src_field = pa_z;
            float              cmin = z_min;
            float              cmax = z_max;

            if (layer.style.gradient_driver == BiomeGradientDriver::SLOPE)
            {
              src_field = &slope_arr;
              cmin = 0.0f;
              cmax = slope_max;
            }
            else if (layer.style.gradient_driver == BiomeGradientDriver::CUSTOM &&
                     pa_driver)
            {
              src_field = pa_driver;
              cmin = d_min;
              cmax = d_max;
            }

            hmap::Array        jitter_arr;
            const hmap::Array *p_jitter = nullptr;
            if (pa_noise && layer.style.gradient_noise_jitter > 0.0f)
            {
              jitter_arr = (*pa_noise) *
                           (layer.style.gradient_noise_jitter * (cmax - cmin));
              p_jitter = &jitter_arr;
            }

            layer_rgb[a] = hmap::colorize(*src_field,
                                          cmin,
                                          cmax,
                                          layer.grad_pos,
                                          layer.grad_cols,
                                          layer.style.gradient_reverse,
                                          p_jitter);
          }
          else if (layer.style.mode == BiomeSurfaceMode::TEXTURE && layer.has_image)
          {
            hmap::Texture tex(shape, 3);
            const auto    uv = region.uv_rect;
            const float   inv_x = shape.x > 1 ? 1.0f / static_cast<float>(shape.x - 1)
                                              : 0.0f;
            const float   inv_y = shape.y > 1 ? 1.0f / static_cast<float>(shape.y - 1)
                                              : 0.0f;

            for (int j = 0; j < shape.y; ++j)
            {
              const float world_v = uv.v_min +
                                    static_cast<float>(j) * inv_y * (uv.v_max - uv.v_min);
              for (int i = 0; i < shape.x; ++i)
              {
                const float world_u = uv.u_min + static_cast<float>(i) * inv_x *
                                                     (uv.u_max - uv.u_min);
                const glm::vec3 c = sample_texture_styled(layer.loaded_image,
                                                          world_u,
                                                          world_v,
                                                          layer.style);
                tex.set_pixel(i, j, {c.r, c.g, c.b});
              }
            }
            layer_rgb[a] = std::move(tex);
          }
          else
          {
            // PALETTE fallback (also used if TEXTURE has no valid image path yet)
            hmap::Texture tex(shape, 3);
            for (int j = 0; j < shape.y; ++j)
              for (int i = 0; i < shape.x; ++i)
              {
                const float     zn = ((*pa_z)(i, j) - z_min) / z_span;
                const float     sn = need_slope ? (slope_arr(i, j) / slope_max) : 0.0f;
                const glm::vec3 c = eval_palette_pixel(entry.biome.colors, zn, sn);
                tex.set_pixel(i, j, {c.r, c.g, c.b});
              }
            layer_rgb[a] = std::move(tex);
          }
        }

        // composite active layers into output RGBA
        hmap::Array *out_r = p_arrays_out[0];
        hmap::Array *out_g = p_arrays_out[1];
        hmap::Array *out_b = p_arrays_out[2];
        hmap::Array *out_a = p_arrays_out.size() > 3 ? p_arrays_out[3] : nullptr;

        const size_t       n_act = active_biomes.size();
        std::vector<float> w_buf(n_act);

        for (int j = 0; j < shape.y; ++j)
          for (int i = 0; i < shape.x; ++i)
          {
            if (solo_index >= 0)
            {
              (*out_r)(i, j) = layer_rgb[0].channels[0](i, j);
              (*out_g)(i, j) = layer_rgb[0].channels[1](i, j);
              (*out_b)(i, j) = layer_rgb[0].channels[2](i, j);
              if (out_a)
                (*out_a)(i, j) = 1.0f;
              continue;
            }

            const float n_val = (pa_noise && edge_breakup > 0.0f)
                                    ? ((*pa_noise)(i, j) - 0.5f) * edge_breakup
                                    : 0.0f;

            float w_sum = 0.0f;
            float max_score = -1e9f;

            for (size_t a = 0; a < n_act; ++a)
            {
              const size_t       k = active_biomes[a];
              const hmap::Array *pa_w = p_arrays_in[weights_offset + k];
              float              w = pa_w ? std::max(0.0f, (*pa_w)(i, j)) : 0.0f;

              if (n_val != 0.0f)
              {
                const float phase = (k % 2 == 0) ? 1.0f : -1.0f;
                w = std::max(0.0f, w + phase * n_val * 0.5f);
              }

              if (sharpness != 1.0f && w > 0.0f)
                w = std::pow(w, sharpness);

              if (blend_mode == BBM_HEIGHT_AWARE)
              {
                const float r = layer_rgb[a].channels[0](i, j);
                const float g = layer_rgb[a].channels[1](i, j);
                const float b = layer_rgb[a].channels[2](i, j);
                const float lum = 0.299f * r + 0.587f * g + 0.114f * b;
                const float score = (w > 1e-5f)
                                        ? (w +
                                           height_contrast *
                                               (lum + layers[k].style.blend_height_bias))
                                        : -10.0f;
                w_buf[a] = score;
                max_score = std::max(max_score, score);
              }
              else
              {
                w_buf[a] = w;
                w_sum += w;
              }
            }

            if (blend_mode == BBM_HEIGHT_AWARE)
            {
              const float inv_tau = 1.0f / std::max(0.05f, 0.25f / sharpness);
              w_sum = 0.0f;
              for (size_t a = 0; a < n_act; ++a)
              {
                w_buf[a] = std::exp((w_buf[a] - max_score) * inv_tau);
                w_sum += w_buf[a];
              }
            }

            const float inv_sum = 1.0f / std::max(w_sum, 1e-8f);
            glm::vec3   col(0.0f);

            if (blend_mode == BBM_SQRT_AVG)
            {
              for (size_t a = 0; a < n_act; ++a)
              {
                const float w = w_buf[a] * inv_sum;
                const float r = layer_rgb[a].channels[0](i, j);
                const float g = layer_rgb[a].channels[1](i, j);
                const float b = layer_rgb[a].channels[2](i, j);
                col.r += w * r * r;
                col.g += w * g * g;
                col.b += w * b * b;
              }
              col = glm::sqrt(glm::max(col, glm::vec3(0.0f)));
            }
            else
            {
              for (size_t a = 0; a < n_act; ++a)
              {
                const float w = w_buf[a] * inv_sum;
                col.r += w * layer_rgb[a].channels[0](i, j);
                col.g += w * layer_rgb[a].channels[1](i, j);
                col.b += w * layer_rgb[a].channels[2](i, j);
              }
            }

            (*out_r)(i, j) = std::clamp(col.r, 0.0f, 1.0f);
            (*out_g)(i, j) = std::clamp(col.g, 0.0f, 1.0f);
            (*out_b)(i, j) = std::clamp(col.b, 0.0f, 1.0f);
            if (out_a)
              (*out_a)(i, j) = 1.0f;
          }
      },
      node.cfg().cm_cpu);

  p_tex->sync_overlap_buffers();

  // --- Optional global topographic residual shading

  if (enable_shading)
  {
    const int   ir = node.val_pixel_radius(A_SHADE_RADIUS);
    const float shade_strength = node.val<float>(A_SHADE_STRENGTH);

    hmap::for_each_tile(
        {p_z},
        p_tex->channels_ptr(),
        [ir, shade_strength](std::vector<const hmap::Array *> p_arrays_in,
                             std::vector<hmap::Array *>       p_arrays_out,
                             const hmap::UvTile &)
        {
          auto [pa_z] = unpack<1>(p_arrays_in);
          auto [r, g, b] = unpack<3>(p_arrays_out);

          hmap::Texture tile_tex(*r, *g, *b);
          hmap::shade_topographic_residual(tile_tex, *pa_z, ir, shade_strength);

          *r = std::move(tile_tex[0]);
          *g = std::move(tile_tex[1]);
          *b = std::move(tile_tex[2]);
        },
        node.cfg().cm_cpu);

    p_tex->sync_overlap_buffers();
  }
}

} // namespace hesiod
