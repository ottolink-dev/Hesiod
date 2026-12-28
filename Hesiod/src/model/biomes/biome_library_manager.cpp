/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

namespace
{

std::string slugify(const std::string &text)
{
  std::string out;
  out.reserve(text.size());

  bool last_underscore = false;

  for (unsigned char ch : text)
  {
    if (std::isalnum(ch))
    {
      out.push_back(static_cast<char>(std::tolower(ch)));
      last_underscore = false;
    }
    else if (!last_underscore && !out.empty())
    {
      out.push_back('_');
      last_underscore = true;
    }
  }

  while (!out.empty() && out.back() == '_')
    out.pop_back();

  return out.empty() ? "biome" : out;
}

std::string get_default_user_biomes_dir()
{
  QString base_dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
  if (base_dir.isEmpty())
    base_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

  QDir dir(base_dir);
  dir.mkpath("biomes");
  return dir.filePath("biomes").toStdString();
}

} // namespace

// --- Singleton & construction

BiomeLibraryManager &BiomeLibraryManager::get_instance()
{
  static BiomeLibraryManager instance;
  return instance;
}

BiomeLibraryManager::BiomeLibraryManager()
{
  Logger::log()->info("BiomeLibraryManager::BiomeLibraryManager: initializing...");
  this->reload();
}

// --- Reloading & paths

std::string BiomeLibraryManager::get_user_library_file_path() const
{
  const std::string dir_str = this->user_dir_override.empty()
                                  ? get_default_user_biomes_dir()
                                  : this->user_dir_override;

  std::error_code ec;
  fs::create_directories(fs::path(dir_str), ec);

  return (fs::path(dir_str) / "user_biomes.json").string();
}

void BiomeLibraryManager::set_user_directory_override(const std::string &dir_path)
{
  this->user_dir_override = dir_path;
  this->reload();
}

void BiomeLibraryManager::reload()
{
  Logger::log()->trace("BiomeLibraryManager::reload");

  this->biomes.clear();
  this->lut_presets.clear();
  this->scalars.clear();

  // --- Locate bundled biome pack

  std::vector<fs::path> bundled_candidates;

  if (qApp)
  {
    fs::path exe_dir(QCoreApplication::applicationDirPath().toStdString());
    bundled_candidates.push_back(exe_dir / "data" / "biomes" / "default_biomes.json");
  }

  bundled_candidates.push_back(fs::path("data/biomes/default_biomes.json"));
  bundled_candidates.push_back(fs::path("Hesiod/data/biomes/default_biomes.json"));

  bool loaded_bundled = false;
  for (const auto &candidate : bundled_candidates)
  {
    std::error_code ec;
    if (fs::exists(candidate, ec) && fs::is_regular_file(candidate, ec))
    {
      this->load_pack_file(candidate.string(), /* is_bundled */ true);
      loaded_bundled = true;
      break;
    }
  }

  if (!loaded_bundled)
  {
    Logger::log()->warn("BiomeLibraryManager::reload: default_biomes.json not found, "
                        "using built-in fallback biomes");
    this->ensure_fallback_defaults();
  }

  // --- Load user library pack

  const std::string user_path = this->get_user_library_file_path();
  std::error_code   ec;
  if (fs::exists(fs::path(user_path), ec))
    this->load_pack_file(user_path, /* is_bundled */ false);

  this->notify_listeners();
}

void BiomeLibraryManager::load_pack_file(const std::string &file_path, bool is_bundled)
{
  Logger::log()->trace("BiomeLibraryManager::load_pack_file: {} (bundled={})",
                       file_path,
                       is_bundled);

  std::ifstream in(file_path);
  if (!in.is_open())
  {
    Logger::log()->error("BiomeLibraryManager::load_pack_file: cannot open {}",
                         file_path);
    return;
  }

  try
  {
    nlohmann::json root;
    in >> root;

    // --- Scalars

    if (root.contains("scalars") && root["scalars"].is_array())
    {
      for (const auto &item : root["scalars"])
      {
        BiomeScalarDef def;
        biome_scalar_def_from_json(item, def);
        def.is_builtin = is_bundled;

        if (def.key.empty())
          continue;

        auto it = std::find_if(this->scalars.begin(),
                               this->scalars.end(),
                               [&](const BiomeScalarDef &s) { return s.key == def.key; });
        if (it == this->scalars.end())
          this->scalars.push_back(std::move(def));
      }
    }

    // --- Biomes

    if (root.contains("biomes") && root["biomes"].is_array())
    {
      for (const auto &item : root["biomes"])
      {
        BiomeRecord rec;
        biome_record_from_json(item, rec);
        rec.is_bundled = is_bundled;

        if (rec.biome.label.empty())
          continue;

        if (rec.id.empty())
          rec.id = this->generate_unique_id(is_bundled ? "builtin" : "user",
                                            rec.biome.label);

        auto it = std::find_if(this->biomes.begin(),
                               this->biomes.end(),
                               [&](const BiomeRecord &b) { return b.id == rec.id; });
        if (it != this->biomes.end())
        {
          if (!it->is_bundled)
            *it = std::move(rec);
        }
        else
        {
          this->biomes.push_back(std::move(rec));
        }
      }
    }

    // --- LUT templates

    if (root.contains("lut_presets") && root["lut_presets"].is_array())
    {
      for (const auto &item : root["lut_presets"])
      {
        BiomeLutData lut;
        biome_lut_data_from_json(item, lut);
        lut.is_bundled = is_bundled;

        // resolve biome_id shortcuts inside bundled templates
        if (item.contains("entries") && item["entries"].is_array())
        {
          for (size_t i = 0; i < item["entries"].size() && i < lut.entries.size(); ++i)
          {
            const auto &ej = item["entries"][i];
            if (!ej.contains("biome") && ej.contains("biome_id") &&
                ej["biome_id"].is_string())
            {
              const std::string bid = ej["biome_id"].get<std::string>();
              if (const BiomeRecord *rec = this->find_biome(bid))
              {
                lut.entries[i].biome = rec->biome;
                lut.entries[i].source_id = rec->id;
                lut.entries[i].display_color = rec->display_color;
                lut.entries[i].modified = false;
              }
            }
          }
        }

        if (lut.id.empty())
          lut.id = this->generate_unique_id(is_bundled ? "lut_builtin" : "lut_user",
                                            lut.name);

        auto it = std::find_if(this->lut_presets.begin(),
                               this->lut_presets.end(),
                               [&](const BiomeLutData &l) { return l.id == lut.id; });
        if (it != this->lut_presets.end())
        {
          if (!it->is_bundled)
            *it = std::move(lut);
        }
        else
        {
          this->lut_presets.push_back(std::move(lut));
        }
      }
    }
  }
  catch (const std::exception &e)
  {
    Logger::log()->error("BiomeLibraryManager::load_pack_file: error parsing {}: {}",
                         file_path,
                         e.what());
  }
}

void BiomeLibraryManager::ensure_fallback_defaults()
{
  this->scalars = {
      {"tree_density", "Tree Density", 0.0f, 1.0f, 0.3f, true},
      {"rock_density", "Rock Density", 0.0f, 1.0f, 0.2f, true},
      {"snow_bias", "Snow Bias", 0.0f, 1.0f, 0.0f, true},
      {"erosion_resistance", "Erosion Resistance", 0.0f, 1.0f, 0.5f, true},
  };

  auto add_fallback = [&](const std::string &id,
                          const std::string &label,
                          const glm::vec3   &base_col,
                          const glm::vec3   &cliff_col,
                          float              tree_d)
  {
    BiomeRecord rec;
    rec.id = id;
    rec.is_bundled = true;
    rec.biome.label = label;
    rec.biome.colors.base = base_col;
    rec.biome.colors.cliff = cliff_col;
    rec.biome.scalars["tree_density"] = tree_d;
    this->biomes.push_back(std::move(rec));
  };

  add_fallback("builtin_desert",
               "Desert",
               {0.76f, 0.65f, 0.42f},
               {0.58f, 0.45f, 0.32f},
               0.02f);
  add_fallback("builtin_grassland",
               "Grassland",
               {0.42f, 0.52f, 0.26f},
               {0.48f, 0.45f, 0.40f},
               0.15f);
  add_fallback("builtin_temperate_forest",
               "Temperate Forest",
               {0.22f, 0.38f, 0.16f},
               {0.42f, 0.40f, 0.37f},
               0.85f);
  add_fallback("builtin_tundra",
               "Tundra",
               {0.48f, 0.50f, 0.42f},
               {0.44f, 0.45f, 0.47f},
               0.05f);

  BiomeLutData lut;
  lut.id = "lut_whittaker";
  lut.name = "Whittaker Earth";
  lut.x_label = "Temperature";
  lut.y_label = "Moisture";
  lut.is_bundled = true;

  if (const auto *b = this->find_biome("builtin_desert"))
    lut.entries.push_back(make_lut_entry_from_record(*b, {0.85f, 0.15f}, 1.0f));
  if (const auto *b = this->find_biome("builtin_grassland"))
    lut.entries.push_back(make_lut_entry_from_record(*b, {0.55f, 0.40f}, 1.0f));
  if (const auto *b = this->find_biome("builtin_temperate_forest"))
    lut.entries.push_back(make_lut_entry_from_record(*b, {0.55f, 0.78f}, 1.0f));
  if (const auto *b = this->find_biome("builtin_tundra"))
    lut.entries.push_back(make_lut_entry_from_record(*b, {0.15f, 0.35f}, 1.0f));

  this->lut_presets.push_back(std::move(lut));
}

bool BiomeLibraryManager::save_user_library() const
{
  const std::string path = this->get_user_library_file_path();
  return this->export_user_pack(path);
}

// --- Biomes CRUD

const std::vector<BiomeRecord> &BiomeLibraryManager::get_biomes() const
{
  return this->biomes;
}

const BiomeRecord *BiomeLibraryManager::find_biome(const std::string &id) const
{
  auto it = std::find_if(this->biomes.begin(),
                         this->biomes.end(),
                         [&](const BiomeRecord &b) { return b.id == id; });
  return it != this->biomes.end() ? &(*it) : nullptr;
}

const BiomeRecord *BiomeLibraryManager::find_biome_by_label(
    const std::string &label) const
{
  auto it = std::find_if(this->biomes.begin(),
                         this->biomes.end(),
                         [&](const BiomeRecord &b) { return b.biome.label == label; });
  return it != this->biomes.end() ? &(*it) : nullptr;
}

std::string BiomeLibraryManager::upsert_user_biome(BiomeRecord record)
{
  record.is_bundled = false;

  if (record.biome.label.empty())
    record.biome.label = "Unnamed Biome";

  // register any new scalar keys used by this biome
  for (const auto &[key, val] : record.biome.scalars)
  {
    if (!this->find_scalar(key))
    {
      BiomeScalarDef def;
      def.key = key;
      def.label = key;
      def.min_val = std::min(0.0f, val);
      def.max_val = std::max(1.0f, val);
      def.default_val = 0.0f;
      def.is_builtin = false;
      this->scalars.push_back(std::move(def));
    }
  }

  auto it = std::find_if(this->biomes.begin(),
                         this->biomes.end(),
                         [&](const BiomeRecord &b) { return b.id == record.id; });

  if (it != this->biomes.end() && !it->is_bundled)
  {
    *it = std::move(record);
    this->save_user_library();
    this->notify_listeners();
    return it->id;
  }

  // bundled records cannot be overwritten in-place; create a new user ID
  if (record.id.empty() || it != this->biomes.end())
    record.id = this->generate_unique_id("user", record.biome.label);

  const std::string saved_id = record.id;
  this->biomes.push_back(std::move(record));
  this->save_user_library();
  this->notify_listeners();
  return saved_id;
}

bool BiomeLibraryManager::delete_user_biome(const std::string &id)
{
  auto it = std::find_if(this->biomes.begin(),
                         this->biomes.end(),
                         [&](const BiomeRecord &b) { return b.id == id; });

  if (it == this->biomes.end() || it->is_bundled)
    return false;

  this->biomes.erase(it);
  this->save_user_library();
  this->notify_listeners();
  return true;
}

std::string BiomeLibraryManager::duplicate_biome(const std::string &id,
                                                 const std::string &new_label)
{
  const BiomeRecord *src = this->find_biome(id);
  if (!src)
    return "";

  BiomeRecord copy = *src;
  copy.id.clear();
  copy.is_bundled = false;
  copy.biome.label = new_label.empty() ? (src->biome.label + " (Copy)") : new_label;

  return this->upsert_user_biome(std::move(copy));
}

// --- LUT templates CRUD

const std::vector<BiomeLutData> &BiomeLibraryManager::get_lut_presets() const
{
  return this->lut_presets;
}

const BiomeLutData *BiomeLibraryManager::find_lut_preset(const std::string &id) const
{
  auto it = std::find_if(this->lut_presets.begin(),
                         this->lut_presets.end(),
                         [&](const BiomeLutData &l) { return l.id == id; });
  return it != this->lut_presets.end() ? &(*it) : nullptr;
}

BiomeLutData BiomeLibraryManager::get_default_lut() const
{
  if (!this->lut_presets.empty())
    return this->lut_presets.front();

  BiomeLutData fallback;
  fallback.name = "Default";
  return fallback;
}

std::string BiomeLibraryManager::upsert_user_lut_preset(BiomeLutData lut)
{
  lut.is_bundled = false;

  if (lut.name.empty())
    lut.name = "Custom LUT";

  auto it = std::find_if(this->lut_presets.begin(),
                         this->lut_presets.end(),
                         [&](const BiomeLutData &l) { return l.id == lut.id; });

  if (it != this->lut_presets.end() && !it->is_bundled)
  {
    *it = std::move(lut);
    this->save_user_library();
    this->notify_listeners();
    return it->id;
  }

  if (lut.id.empty() || it != this->lut_presets.end())
    lut.id = this->generate_unique_id("lut_user", lut.name);

  const std::string saved_id = lut.id;
  this->lut_presets.push_back(std::move(lut));
  this->save_user_library();
  this->notify_listeners();
  return saved_id;
}

bool BiomeLibraryManager::delete_user_lut_preset(const std::string &id)
{
  auto it = std::find_if(this->lut_presets.begin(),
                         this->lut_presets.end(),
                         [&](const BiomeLutData &l) { return l.id == id; });

  if (it == this->lut_presets.end() || it->is_bundled)
    return false;

  this->lut_presets.erase(it);
  this->save_user_library();
  this->notify_listeners();
  return true;
}

// --- Scalar schema registry

const std::vector<BiomeScalarDef> &BiomeLibraryManager::get_scalars() const
{
  return this->scalars;
}

const BiomeScalarDef *BiomeLibraryManager::find_scalar(const std::string &key) const
{
  auto it = std::find_if(this->scalars.begin(),
                         this->scalars.end(),
                         [&](const BiomeScalarDef &s) { return s.key == key; });
  return it != this->scalars.end() ? &(*it) : nullptr;
}

bool BiomeLibraryManager::register_scalar(BiomeScalarDef def)
{
  if (def.key.empty())
    return false;

  if (this->find_scalar(def.key))
    return false;

  if (def.label.empty())
    def.label = def.key;

  def.is_builtin = false;
  this->scalars.push_back(std::move(def));
  this->save_user_library();
  this->notify_listeners();
  return true;
}

// --- Import / Export

bool BiomeLibraryManager::import_pack(const std::string &file_path)
{
  std::error_code ec;
  if (!fs::exists(fs::path(file_path), ec))
    return false;

  const size_t before_b = this->biomes.size();
  const size_t before_l = this->lut_presets.size();

  this->load_pack_file(file_path, /* is_bundled */ false);
  this->save_user_library();
  this->notify_listeners();

  return this->biomes.size() >= before_b && this->lut_presets.size() >= before_l;
}

bool BiomeLibraryManager::export_user_pack(const std::string &file_path) const
{
  try
  {
    nlohmann::json root;
    root["format_version"] = 1;

    nlohmann::json scalars_json = nlohmann::json::array();
    for (const auto &s : this->scalars)
      if (!s.is_builtin)
        scalars_json.push_back(biome_scalar_def_to_json(s));
    root["scalars"] = std::move(scalars_json);

    nlohmann::json biomes_json = nlohmann::json::array();
    for (const auto &b : this->biomes)
      if (!b.is_bundled)
        biomes_json.push_back(biome_record_to_json(b));
    root["biomes"] = std::move(biomes_json);

    nlohmann::json luts_json = nlohmann::json::array();
    for (const auto &l : this->lut_presets)
      if (!l.is_bundled)
        luts_json.push_back(biome_lut_data_to_json(l));
    root["lut_presets"] = std::move(luts_json);

    std::ofstream out(file_path);
    if (!out.is_open())
    {
      Logger::log()->error("BiomeLibraryManager::export_user_pack: cannot write {}",
                           file_path);
      return false;
    }

    out << root.dump(2);
    return true;
  }
  catch (const std::exception &e)
  {
    Logger::log()->error("BiomeLibraryManager::export_user_pack: exception {}", e.what());
    return false;
  }
}

// --- Change notifications

size_t BiomeLibraryManager::add_change_listener(std::function<void()> callback)
{
  const size_t token = this->next_listener_token++;
  this->listeners.emplace_back(token, std::move(callback));
  return token;
}

void BiomeLibraryManager::remove_change_listener(size_t token)
{
  this->listeners.erase(std::remove_if(this->listeners.begin(),
                                       this->listeners.end(),
                                       [token](const auto &pair)
                                       { return pair.first == token; }),
                        this->listeners.end());
}

void BiomeLibraryManager::notify_listeners()
{
  // copy callbacks so listeners can safely unsubscribe during notification
  auto snapshot = this->listeners;
  for (const auto &[_, cb] : snapshot)
    if (cb)
      cb();
}

std::string BiomeLibraryManager::generate_unique_id(const std::string &prefix,
                                                    const std::string &base_name) const
{
  const std::string stem = prefix + "_" + slugify(base_name);

  auto exists = [&](const std::string &candidate)
  {
    return this->find_biome(candidate) != nullptr ||
           this->find_lut_preset(candidate) != nullptr;
  };

  if (!exists(stem))
    return stem;

  for (int idx = 2; idx < 10000; ++idx)
  {
    const std::string candidate = stem + "_" + std::to_string(idx);
    if (!exists(candidate))
      return candidate;
  }

  return stem + "_x";
}

} // namespace hesiod
