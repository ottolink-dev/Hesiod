/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <any>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "gnode/node.hpp"

#include "meta/core/container_group.hpp"

#include "hesiod/model/graph/graph_config.hpp"
#include "hesiod/model/nodes/node_runtime_info.hpp"

// clang-format off
#define CONFIG(obj) obj.get_config_ref()->shape, obj.get_config_ref()->tile_shape, obj.get_config_ref()->halo, obj.get_config_ref()->storage_mode
#define CONFIG_TEX(obj) obj.get_config_ref()->shape, obj.get_config_ref()->tile_shape, obj.get_config_ref()->halo, 4, obj.get_config_ref()->storage_mode
// clang-format on

namespace hesiod
{

class GraphNode; // forward

// helper
std::string map_type_name(const std::string &typeid_name);

// what BaseNode::export_now() did
struct ExportResult
{
  std::vector<std::filesystem::path> files;          // written, with their full path
  bool                               failed = false; // see the log
  bool                               busy = false;   // computing in the background
};

// =====================================
// BaseNode
// =====================================
class BaseNode : public gnode::Node, public std::enable_shared_from_this<BaseNode>
{
public:
  // --- Constructors ---
  BaseNode() = default;
  BaseNode(const std::string &label, std::weak_ptr<GraphConfig> config);

  std::shared_ptr<BaseNode> get_shared();

  // --- Configuration ---
  const GraphConfig                 &cfg() const;
  std::shared_ptr<const GraphConfig> get_config_ref() const;
  void                               propagate_config_change();

  // the shape of the graph when its data was last computed, 0 if never
  glm::ivec2 get_computed_shape() const { return this->computed_shape; }

  // --- Runtime info ---
  NodeRuntimeInfo get_runtime_info() const;
  float           get_memory_usage() const;
  std::string     runtime_info_to_string(const char separator = ',') const;
  void            update_runtime_info(NodeRuntimeStep step);

  // --- Identification ---
  std::string get_id() const;
  void        set_id(const std::string &new_id);
  std::string get_category() const;
  std::string get_comment() const;
  void        set_comment(const std::string &new_comment);
  std::string get_node_type() const;

  // --- Compute ---
  void         compute() override;
  virtual void on_settings_changed() {}
  void         set_compute_fct(std::function<void(BaseNode &node)> new_compute_fct);

  // --- Export (Export* nodes) ---

  // compute this node once and write its files even when its auto export is
  // off; the attribute itself is left alone
  ExportResult export_now();
  bool         is_export_forced() const { return this->export_forced; }

  // to call by the node function for each file it is about to write
  void add_exported_file(const std::filesystem::path &path);

  // Called on the caller/GUI thread right before an async pass computes on
  // worker threads (see gnode::GraphWorker): it computes from a snapshot of its
  // settings, which stay editable meanwhile, and its data is not handed out to
  // other threads until it is done (nullptr from get_value_ref, as for an empty port).
  void on_pre_async_compute() override;
  void on_async_compute_cancelled() override;

  void begin_background_compute();
  void cancel_background_compute() { this->computing = false; } // not computed after all

  // gnode::Node accessors, see begin_background_compute()
  template <typename T> T *get_value_ref(int port_index) const
  {
    return this->is_port_busy(port_index) ? nullptr
                                          : gnode::Node::get_value_ref<T>(port_index);
  }

  template <typename T> T *get_value_ref(const std::string &port_label) const
  {
    return this->is_port_busy(this->get_port_index(port_label))
               ? nullptr
               : gnode::Node::get_value_ref<T>(port_label);
  }

  void *get_value_ref_void(int port_index) const
  {
    return this->is_port_busy(port_index) ? nullptr
                                          : gnode::Node::get_value_ref_void(port_index);
  }

  // --- Serialization ---
  virtual void           json_from(nlohmann::json const &json);
  virtual nlohmann::json json_to() const;
  nlohmann::json         node_parameters_to_json() const;

  // --- Documentation ---
  nlohmann::json get_documentation() const;
  std::string    get_documentation_html() const;
  std::string    get_documentation_short() const;
  std::string    get_documentation_short_html() const;
  void           update_attributes_tool_tip();

  using gnode::Node::get_port_type;
  gnode::PortType get_port_type(int port_index) const;

  // --- Meta Accessors & Helpers ---
  template <typename T> decltype(auto) val(const std::string &key) const
  {
    return this->get_meta_group().current().value<T>(key);
  }

  template <typename T> T val_enum(const std::string &key) const
  {
    return static_cast<T>(this->val<int>(key));
  }

  glm::vec2 val_wavenumber(const std::string &key) const
  {
    return this->cfg().scale_wavenumber(this->val<glm::vec2>(key));
  }

  int val_pixel_radius(const std::string &key, int min_val = 1) const
  {
    return std::max(min_val,
                    static_cast<int>(this->val<float>(key) * this->cfg().shape.x));
  }

  float val_talus(const std::string &key) const
  {
    return this->val<float>(key) / static_cast<float>(this->cfg().shape.x);
  }

  template <typename T> void set_value(const std::string &key, T new_value)
  {
    this->get_meta_group().current().value<T>(key) = new_value;
  }

  template <typename T>
  decltype(auto) metadata_val(const std::string &key, const std::string &meta_key) const
  {
    const meta::AbstractAttribute *handle = this->get_meta_group().current().find(key);
    return handle->metadata().value<T>(meta_key);
  }

  template <typename T>
  void set_metadata(const std::string &key, const std::string &meta_key, T new_value)
  {
    meta::AbstractAttribute *handle = this->get_meta_group().current().find(key);
    handle->metadata().value<T>(meta_key) = new_value;
  }

  template <typename T>
  decltype(auto) state_val(const std::string &key, const std::string &meta_key) const
  {
    const meta::AbstractAttribute *handle = this->get_meta_group().current().find(key);
    return handle->state().value<T>(meta_key);
  }

  template <typename T>
  void set_state(const std::string &key, const std::string &meta_key, T new_value)
  {
    meta::AbstractAttribute *handle = this->get_meta_group().current().find(key);
    handle->state().value<T>(meta_key) = new_value;
  }

  template <typename T> meta::Attribute<T> *attr(const std::string &key)
  {
    auto *p = this->get_meta_group().current().find(key);
    if (!p)
      return nullptr;
    return p->template try_cast<meta::Attribute<T>>();
  }

  meta::ContainerGroup       &get_meta_group(); // lazily creates group + "main" container
  const meta::ContainerGroup &get_meta_group() const;
  void                        set_current_group(const std::string &group_name);
  void                        set_current_category(const std::string &category);
  const std::string &get_current_category() const { return this->current_category; }

  void                  finalize_attributes();
  const nlohmann::json &get_initial_meta_state() const
  {
    return this->initial_meta_state;
  }

  /** @brief Default value of an attribute, or an empty any if there is none.
   *
   * Taken straight off the attribute at finalize time, so it covers every type
   * the node can hold rather than the handful that survive a round trip
   * through json. The properties panel uses it to decide what counts as
   * modified.
   */
  std::any get_initial_default(const std::string &container_name,
                               const std::string &key) const;

  void reseed(bool backward);

  // --- Callbacks - "signals" equivalent
  std::function<void(const std::string &id)> compute_finished;
  std::function<void(const std::string &id)> compute_started;

private:
  bool is_port_busy(int port_index) const;

  // --- Members ---
  std::unique_ptr<meta::ContainerGroup> meta_group;        // attribute storage
  std::unique_ptr<meta::ContainerGroup> frozen_meta_group; // see begin_background_compute
  std::atomic<bool>                     computing = false; // in the background
  std::atomic<bool>                     export_forced = false; // see export_now()
  std::vector<std::filesystem::path>    exported_files;        // of that run
  glm::ivec2                            computed_shape = {0, 0};
  std::string                           current_category = "Main Parameters";

  // container state captured at finalize time; toolbar "Reset Settings" restores it
  nlohmann::json initial_meta_state;

  // the same snapshot as live values, keyed by container then attribute name
  std::map<std::string, std::map<std::string, std::any>> initial_meta_defaults;

  std::string                         category;
  std::string                         comment;
  std::weak_ptr<GraphConfig>          config; // owned by GraphNode
  nlohmann::json                      documentation;
  NodeRuntimeInfo                     runtime_info;
  std::function<void(BaseNode &node)> compute_fct = nullptr;
};

// =====================================
// Node-related enums
// =====================================
enum BlendingMethod : int
{
  ADD,
  EXCLUSION_BLEND,
  GRADIENTS,
  MAXIMUM,
  MAXIMUM_SMOOTH,
  MINIMUM,
  MINIMUM_SMOOTH,
  MULTIPLY,
  MULTIPLY_ADD,
  NEGATE,
  OVERLAY,
  REPLACE,
  SOFT,
  SUBSTRACT,
};

enum ExportFormat : int
{
  PNG8BIT,
  PNG16BIT,
  RAW16BIT,
  EXR32BIT,
};

enum MaskCombineMethod : int
{
  UNION,
  INTERSECTION,
  EXCLUSION,
};

// --- helpers

void setup_background_image_for_cloud_attribute(BaseNode          &node,
                                                const std::string &attribute_key,
                                                const std::string &port_id);

void setup_histogram_for_range_attribute(BaseNode          &node,
                                         const std::string &attribute_key,
                                         const std::string &port_id);

} // namespace hesiod
