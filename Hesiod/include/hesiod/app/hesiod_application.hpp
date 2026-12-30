/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <memory>

#include <QApplication>
#include <QCoreApplication>
#include <QMenu>
#include <QPointer>
#include <QProgressBar>
#include <QStandardPaths>
#include <QTimer>

#include "nlohmann/json.hpp"

#include "hesiod/app/app_context.hpp"
#include "hesiod/app/autosave_manager.hpp"
#include "hesiod/bridges/blender/blender_streamer.hpp"
#include "hesiod/gui/widgets/containers/main_window.hpp"
#include "hesiod/gui/widgets/dialogs/app_settings_window.hpp"
#include "hesiod/gui/widgets/graph_config_widgets/bake_config_dialog.hpp"

#define HSD_CTX                                                                          \
  static_cast<hesiod::HesiodApplication *>(QCoreApplication::instance())->get_context()

#define HSD_APP static_cast<hesiod::HesiodApplication *>(QCoreApplication::instance())

namespace hesiod
{

// forward
class CrashReports;
class ProjectUI;
class TitleAction;
class UpdateDialog;
class UpdateService;

// =====================================
// HesiodApplication
// =====================================
class HesiodApplication : public QApplication
{
  Q_OBJECT
public:
  enum class StartupMode
  {
    Normal,
    ContextOnly // CPU/Qt integration tests: no engine, services or main window
  };

  HesiodApplication(int &argc, char **argv, StartupMode mode = StartupMode::Normal);
  ~HesiodApplication();

  bool is_headless() const;
  int  get_exit_code() const;
  void load_project_model_and_ui(const std::string &fname = "", bool keep_name = true);
  /// Writes the project file. Returns false, after warning the user, when the
  /// file could not be written; the project then stays dirty and keeps its
  /// recovery snapshot.
  bool save_project_model_and_ui(const std::string &fname);
  void save_backup(const std::string &fname);
  /// Everything a .hsd file holds: model, UI state (when a ProjectUI exists),
  /// version and timestamp. Shared by the real save and the autosave snapshot.
  nlohmann::json project_file_json() const;
  void           show();

  void notify(const std::string &msg = "", int timeout = 5000);

  // returns true when the caller may discard the current project (clean,
  // saved on request, or explicitly discarded); false aborts the action
  bool confirm_discard_unsaved_changes(const QString &action_title);

  // --- Context
  QApplication &get_qapp();

  BlenderStreamer  &get_blender_streamer();
  TcpStreamer      &get_houdini_streamer();
  AppContext       &get_context();
  const AppContext &get_context() const;
  ProjectUI        *get_project_ui_ref();
  AutosaveManager  *get_autosave_manager_ref(); // null in headless/test modes

  // the folder relative export paths start from: the project's, Documents/Hesiod
  // exports while it is not saved, the launch folder on the command line
  std::filesystem::path export_base_dir() const;

  // 2D viewer or 3D renderer (qtr::RenderType) for every graph viewer; the
  // switch itself is on each viewport's toolbar
  void set_viewer_render_type(int new_type);
  int  get_viewer_render_type() const { return this->viewer_render_type; }

  // the settings of AppSettings::Online changed
  void apply_online_settings();

public slots:
  void on_export_batch();

private slots:
  // --- User actions
  void on_application_settings_action();
  void on_check_for_updates();
  void on_load();
  void on_load_ready_made();
  void on_new();
  void on_online_help();
  void on_open_discord();
  void on_project_settings();
  void on_quit();
  void on_open_recent(const std::string &fname);
  void on_save();
  void on_save_as();
  void on_save_copy();
  void on_toggle_node_library_pan();
  void on_rename_project();
  void on_reveal_project();
  void show_about();
  void show_quick_help();

  // --- Internal
  void on_project_name_changed();

private:
  void    add_recent_file(const std::string &fname);
  QString project_display_name() const;           // "Untitled" when it has no name yet
  void    step_ui_scale(int direction);           // +1 / -1: 10 % zoom steps; 0: reset
  std::filesystem::path default_bake_dir() const; // where a bake goes by default
  void                  cleanup();
  // startup: prompt for each pending recovery snapshot; true when one was restored
  bool offer_recovery();
  bool restore_snapshot(const AutosaveManager::Entry &entry);
  void rebuild_recent_files_menu();
  void setup_menu_bar();
  void setup_online();
  void setup_title_bar();
  void show_project_menu(const QPoint &global_pos);

  // --- Updates and crash reports (GUI mode only)
  void offer_crash_reports();
  void report_last_update();
  void show_update_dialog();
  void refresh_update_action();

  // --- Members (respect order for deletion)
  AppContext                       context;
  MainWindow                      *main_window = nullptr; // null in headless CLI modes
  std::unique_ptr<ProjectUI>       project_ui;            // because top-level UI
  std::unique_ptr<AutosaveManager> autosave;              // GUI mode only
  AppSettingsWindow               *app_settings_window;   // owned by MainWindow

  QMenu            *recent_files_menu = nullptr;  // owned by the menu bar
  QPointer<QAction> show_node_library_pan_action; // owned by the menu bar

  BlenderStreamer blender_streamer;
  TcpStreamer     houdini_streamer{9002, "HoudiniStreamer"};

  UpdateService         *updates = nullptr;       // child of this
  CrashReports          *crash_reports = nullptr; // child of this
  QPointer<TitleAction>  update_action;           // owned by the title bar
  QPointer<TitleAction>  discord_action;          // owned by the title bar
  QPointer<UpdateDialog> active_update_dialog;
  QTimer                 update_timer;
  std::string            announced_version;
  bool                   update_check_asked = false; // from the menu: answer even "no"

  // name given to a project that has no file yet: shown in the title bar and
  // proposed as the file name by the first Save As
  std::string pending_project_name;

  // viewer mode (qtr::RenderType), applied to every graph viewer, including
  // those of projects opened later
  int viewer_render_type = 1;

  bool headless = false;
  int  headless_exit_code = 0;
};

} // namespace hesiod
