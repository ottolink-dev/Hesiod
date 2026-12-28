/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/biome_serialization.hpp"

namespace hesiod
{

namespace
{

nlohmann::json vec3_to_json(const glm::vec3 &v)
{
  return nlohmann::json::array({v.x, v.y, v.z});
}

void vec3_from_json(const nlohmann::json &j, glm::vec3 &v)
{
  if (!j.is_array() || j.size() < 3)
    return;

  v.x = std::clamp(j[0].get<float>(), 0.0f, 1.0f);
  v.y = std::clamp(j[1].get<float>(), 0.0f, 1.0f);
  v.z = std::clamp(j[2].get<float>(), 0.0f, 1.0f);
}

} // namespace

// --- Helpers

glm::vec3 get_biome_display_color(const BiomeRecord &record)
{
  if (record.display_color.has_value())
    return *record.display_color;

  return record.biome.get_color();
}

glm::vec3 get_entry_display_color(const BiomeLutEntryData &entry)
{
  if (entry.display_color.has_value())
    return *entry.display_color;

  return entry.biome.get_color();
}

BiomeLutEntryData make_lut_entry_from_record(const BiomeRecord &record,
                                             const glm::vec2   &centroid,
                                             float              weight)
{
  BiomeLutEntryData entry;
  entry.biome = record.biome;
  entry.source_id = record.id;
  entry.modified = false;
  entry.centroid = {std::clamp(centroid.x, 0.0f, 1.0f),
                    std::clamp(centroid.y, 0.0f, 1.0f)};
  entry.weight = std::max(weight, 0.05f);
  entry.display_color = record.display_color;
  entry.surface = record.surface;
  return entry;
}

hmap::BiomeLUT to_hmap_lut(const BiomeLutData &data)
{
  hmap::BiomeLUT lut(2);

  for (const auto &entry : data.entries)
    lut.add(entry.biome,
            entry.centroid.x,
            entry.centroid.y,
            std::max(entry.weight, 1e-4f));

  return lut;
}

// --- JSON serialization

nlohmann::json biome_colors_to_json(const hmap::BiomeColors &colors)
{
  return nlohmann::json{
      {"base", vec3_to_json(colors.base)},
      {"dry", vec3_to_json(colors.dry)},
      {"subsoil", vec3_to_json(colors.subsoil)},
      {"sediment", vec3_to_json(colors.sediment)},
      {"cliff", vec3_to_json(colors.cliff)},
      {"ridge", vec3_to_json(colors.ridge)},
      {"cover", vec3_to_json(colors.cover)},
  };
}

void biome_colors_from_json(const nlohmann::json &j, hmap::BiomeColors &colors)
{
  if (!j.is_object())
    return;

  if (j.contains("base"))
    vec3_from_json(j["base"], colors.base);
  if (j.contains("dry"))
    vec3_from_json(j["dry"], colors.dry);
  if (j.contains("subsoil"))
    vec3_from_json(j["subsoil"], colors.subsoil);
  if (j.contains("sediment"))
    vec3_from_json(j["sediment"], colors.sediment);
  if (j.contains("cliff"))
    vec3_from_json(j["cliff"], colors.cliff);
  if (j.contains("ridge"))
    vec3_from_json(j["ridge"], colors.ridge);
  if (j.contains("cover"))
    vec3_from_json(j["cover"], colors.cover);
}

nlohmann::json biome_to_json(const hmap::Biome &biome)
{
  nlohmann::json scalars_json = nlohmann::json::object();

  for (const auto &[key, val] : biome.scalars)
    scalars_json[key] = val;

  return nlohmann::json{
      {"label", biome.label},
      {"colors", biome_colors_to_json(biome.colors)},
      {"scalars", scalars_json},
  };
}

void biome_from_json(const nlohmann::json &j, hmap::Biome &biome)
{
  if (!j.is_object())
    return;

  biome.label = j.value("label", std::string{});

  if (j.contains("colors"))
    biome_colors_from_json(j["colors"], biome.colors);

  biome.scalars.clear();
  if (j.contains("scalars") && j["scalars"].is_object())
  {
    for (const auto &[key, val] : j["scalars"].items())
      if (val.is_number())
        biome.scalars[key] = val.get<float>();
  }
}

nlohmann::json biome_scalar_def_to_json(const BiomeScalarDef &def)
{
  return nlohmann::json{
      {"key", def.key},
      {"label", def.label},
      {"min", def.min_val},
      {"max", def.max_val},
      {"default", def.default_val},
  };
}

void biome_scalar_def_from_json(const nlohmann::json &j, BiomeScalarDef &def)
{
  if (!j.is_object())
    return;

  def.key = j.value("key", std::string{});
  def.label = j.value("label", def.key);
  def.min_val = j.value("min", 0.0f);
  def.max_val = j.value("max", 1.0f);
  def.default_val = j.value("default", 0.0f);
}

nlohmann::json biome_record_to_json(const BiomeRecord &record)
{
  nlohmann::json j = {
      {"id", record.id},
      {"biome", biome_to_json(record.biome)},
      {"tags", record.tags},
  };

  if (record.display_color.has_value())
    j["display_color"] = vec3_to_json(*record.display_color);

  j["surface"] = biome_surface_style_to_json(record.surface);

  return j;
}

void biome_record_from_json(const nlohmann::json &j, BiomeRecord &record)
{
  if (!j.is_object())
    return;

  record.id = j.value("id", std::string{});

  if (j.contains("biome"))
    biome_from_json(j["biome"], record.biome);
  else
    biome_from_json(j, record.biome);

  record.tags.clear();
  if (j.contains("tags") && j["tags"].is_array())
  {
    for (const auto &tag : j["tags"])
      if (tag.is_string())
        record.tags.push_back(tag.get<std::string>());
  }

  record.display_color.reset();
  if (j.contains("display_color") && j["display_color"].is_array() &&
      j["display_color"].size() >= 3)
  {
    glm::vec3 col(0.5f);
    vec3_from_json(j["display_color"], col);
    record.display_color = col;
  }

  record.surface = BiomeSurfaceStyle{};
  if (j.contains("surface"))
    biome_surface_style_from_json(j["surface"], record.surface);
}

nlohmann::json biome_lut_entry_to_json(const BiomeLutEntryData &entry)
{
  nlohmann::json j = {
      {"biome", biome_to_json(entry.biome)},
      {"source_id", entry.source_id},
      {"modified", entry.modified},
      {"centroid", nlohmann::json::array({entry.centroid.x, entry.centroid.y})},
      {"weight", entry.weight},
  };

  if (entry.display_color.has_value())
    j["display_color"] = vec3_to_json(*entry.display_color);

  j["surface"] = biome_surface_style_to_json(entry.surface);

  return j;
}

void biome_lut_entry_from_json(const nlohmann::json &j, BiomeLutEntryData &entry)
{
  if (!j.is_object())
    return;

  if (j.contains("biome"))
    biome_from_json(j["biome"], entry.biome);

  entry.source_id = j.value("source_id", std::string{});
  entry.modified = j.value("modified", false);
  entry.weight = std::max(j.value("weight", 1.0f), 0.05f);

  entry.surface = BiomeSurfaceStyle{};
  if (j.contains("surface"))
    biome_surface_style_from_json(j["surface"], entry.surface);

  if (j.contains("centroid") && j["centroid"].is_array() && j["centroid"].size() >= 2)
  {
    entry.centroid.x = std::clamp(j["centroid"][0].get<float>(), 0.0f, 1.0f);
    entry.centroid.y = std::clamp(j["centroid"][1].get<float>(), 0.0f, 1.0f);
  }

  entry.display_color.reset();
  if (j.contains("display_color") && j["display_color"].is_array() &&
      j["display_color"].size() >= 3)
  {
    glm::vec3 col(0.5f);
    vec3_from_json(j["display_color"], col);
    entry.display_color = col;
  }
}

nlohmann::json biome_lut_data_to_json(const BiomeLutData &data)
{
  nlohmann::json entries_json = nlohmann::json::array();

  for (const auto &entry : data.entries)
    entries_json.push_back(biome_lut_entry_to_json(entry));

  return nlohmann::json{
      {"id", data.id},
      {"name", data.name},
      {"x_label", data.x_label},
      {"y_label", data.y_label},
      {"entries", entries_json},
  };
}

void biome_lut_data_from_json(const nlohmann::json &j, BiomeLutData &data)
{
  if (!j.is_object())
    return;

  data.id = j.value("id", std::string{});
  data.name = j.value("name", std::string{"Custom LUT"});
  data.x_label = j.value("x_label", std::string{"Temperature"});
  data.y_label = j.value("y_label", std::string{"Moisture"});

  data.entries.clear();
  if (j.contains("entries") && j["entries"].is_array())
  {
    for (const auto &item : j["entries"])
    {
      BiomeLutEntryData entry;
      biome_lut_entry_from_json(item, entry);
      data.entries.push_back(std::move(entry));
    }
  }
}

std::string biome_lut_data_to_string(const BiomeLutData &data)
{
  return biome_lut_data_to_json(data).dump();
}

BiomeLutData biome_lut_data_from_string(const std::string &str)
{
  BiomeLutData data;
  if (str.empty())
    return data;

  try
  {
    const nlohmann::json j = nlohmann::json::parse(str);
    biome_lut_data_from_json(j, data);
  }
  catch (const std::exception &e)
  {
    Logger::log()->error("biome_lut_data_from_string: parse error: {}", e.what());
  }

  return data;
}

} // namespace hesiod
