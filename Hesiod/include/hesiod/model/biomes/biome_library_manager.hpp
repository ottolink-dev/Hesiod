/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "hesiod/model/biomes/biome_serialization.hpp"

namespace hesiod
{

/**
 * @class BiomeLibraryManager
 * @brief Persistent global library of bundled and user-editable Biomes, 2D LUT
 * templates, and shared scalar key definitions.
 */
class BiomeLibraryManager
{
public:
  static BiomeLibraryManager &get_instance();

  // --- Reloading & paths

  void        reload();
  std::string get_user_library_file_path() const;

  // override user directory (useful for isolated tests); pass "" to restore default
  void set_user_directory_override(const std::string &dir_path);

  // --- Biomes

  const std::vector<BiomeRecord> &get_biomes() const;
  const BiomeRecord              *find_biome(const std::string &id) const;
  const BiomeRecord              *find_biome_by_label(const std::string &label) const;

  std::string upsert_user_biome(BiomeRecord record);
  bool        delete_user_biome(const std::string &id);
  std::string duplicate_biome(const std::string &id, const std::string &new_label = "");

  // --- LUT templates

  const std::vector<BiomeLutData> &get_lut_presets() const;
  const BiomeLutData              *find_lut_preset(const std::string &id) const;
  BiomeLutData                     get_default_lut() const;

  std::string upsert_user_lut_preset(BiomeLutData lut);
  bool        delete_user_lut_preset(const std::string &id);

  // --- Scalar schema registry

  const std::vector<BiomeScalarDef> &get_scalars() const;
  const BiomeScalarDef              *find_scalar(const std::string &key) const;
  bool                               register_scalar(BiomeScalarDef def);

  // --- Import / Export

  bool import_pack(const std::string &file_path);
  bool export_user_pack(const std::string &file_path) const;

  // --- Change notifications (UI widgets subscribe to refresh lists)

  size_t add_change_listener(std::function<void()> callback);
  void   remove_change_listener(size_t token);

private:
  BiomeLibraryManager();
  ~BiomeLibraryManager() = default;

  BiomeLibraryManager(const BiomeLibraryManager &) = delete;
  BiomeLibraryManager &operator=(const BiomeLibraryManager &) = delete;

  void        load_pack_file(const std::string &file_path, bool is_bundled);
  void        ensure_fallback_defaults();
  bool        save_user_library() const;
  void        notify_listeners();
  std::string generate_unique_id(const std::string &prefix,
                                 const std::string &base_name) const;

  std::string user_dir_override;

  std::vector<BiomeRecord>    biomes;
  std::vector<BiomeLutData>   lut_presets;
  std::vector<BiomeScalarDef> scalars;

  size_t                                                next_listener_token = 1;
  std::vector<std::pair<size_t, std::function<void()>>> listeners;
};

} // namespace hesiod
