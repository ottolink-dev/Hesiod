/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextEdit>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <omp.h>

#include "meta_qt/designs/stock/stock.hpp"

#include "highmap/adapters/opencv.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/openmp.hpp"

#include "gnode/graph_worker.hpp"
#include "hesiod/app/bundle_runtime.hpp"
#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/app/online/build_info.hpp"
#include "hesiod/app/online/crash_handler.hpp"
#include "hesiod/app/online/crash_report.hpp"
#include "hesiod/app/online/links.hpp"
#include "hesiod/app/online/update_apply.hpp"
#include "hesiod/app/online/update_service.hpp"
#include "hesiod/app/ui_scale.hpp"
#include "hesiod/cli/batch_mode.hpp"
#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/gui/project_ui.hpp"
#include "hesiod/gui/undo/undo_manager.hpp"
#include "hesiod/gui/widgets/biomes/biome_library_widget.hpp"
#include "hesiod/gui/widgets/containers/graph_manager_widget.hpp"
#include "hesiod/gui/widgets/containers/graph_tabs_widget.hpp"
#include "hesiod/gui/widgets/dialogs/about_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/batch_export_progress_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/color_picker_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/crash_report_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/documentation_popup.hpp"
#include "hesiod/gui/widgets/dialogs/error_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/example_selector_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/message_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/node_inspector_widget.hpp"
#include "hesiod/gui/widgets/dialogs/project_settings_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/splash_screen.hpp"
#include "hesiod/gui/widgets/dialogs/update_dialog.hpp"
#include "hesiod/gui/widgets/graph_config_widgets/bake_config_dialog.hpp"
#include "hesiod/gui/widgets/shell/focus_navigator.hpp"
#include "hesiod/gui/widgets/shell/menu_animator.hpp"
#include "hesiod/gui/widgets/shell/menu_chrome.hpp"
#include "hesiod/gui/widgets/shell/title_action.hpp"
#include "hesiod/gui/widgets/shell/window_chrome.hpp"
#include "hesiod/gui/widgets/utils/fractional_repaint_filter.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/gui/widgets/utils/tool_tip_blocker.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/constants/color_gradient.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/graph_manager/graph_manager.hpp"
#include "hesiod/model/utils.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

HesiodApplication::HesiodApplication(int &argc, char **argv, StartupMode mode)
    : QApplication(argc, argv), context(
                                    []
                                    {
                                      // AppContext's member constructors load icons, so
                                      // establish bundled resource paths before
                                      // constructing the context, after Qt is ready.
                                      initialize_bundle_runtime();
                                      return AppContext{};
                                    }())
{
  Logger::log()->trace("HesiodApplication::HesiodApplication");

  // --- Initialization

  // context
  this->context.initialize();

  if (mode == StartupMode::ContextOnly)
  {
    meta::qt::stock::register_design();
    this->headless = true;
    this->context.headless = true;
    return;
  }

  // force icons visibility in the menu bar
  this->setAttribute(Qt::AA_DontShowIconsInMenus, false);
#ifdef Q_OS_MACOS
  // the stylesheets are written against Fusion/Windows: the native mac style
  // hides spin box text, opens native combo popups and leaves focus/hover seams
  QApplication::setStyle("Fusion");
#endif
  QStyle *style = QApplication::style();
  style->setProperty("iconInMenu", true);
  QApplication::setStyle(style);

  // what a crash report says about this build and this computer
  crash::set_info("commit", BuildInfo::current().commit);
  crash::set_info("channel", BuildInfo::current().channel);
  crash::set_info("platform", service_platform());
  crash::set_info("system", QSysInfo::prettyProductName().toStdString());

  // start OpenCL
  hmap::gpu::init_opencl();
  crash::set_info("gpu", clwrapper::DeviceManager::get_instance().get_device_name());

  // init OpenMP
  hmap::init_openmp(this->context.app_settings.global.omp_num_threads);

  // OpenCV info
  const std::string cv_log_fname = "opencv_build_information.log";
  Logger::log()->trace(
      "HesiodApplication::HesiodApplication: OpenCV build information dumped in: {}",
      cv_log_fname);
  string_to_file(hmap::get_opencv_build_information(), cv_log_fname);

  // for colormaps loading
  hesiod::ColorGradientManager::get_instance();

  // Blender streamer
  this->blender_streamer.start();

  // meta design registration
  meta::qt::stock::register_design();

  // --- Batch CLI mode if requested

  args::ArgumentParser parser("Hesiod.");
  std::string          startup_file;
  int                  ret = cli::parse_args(parser, argc, argv, startup_file);

  if (ret >= 0)
  {
    // stop here, skip the rest
    this->headless = true;
    this->context.headless = true;
    this->headless_exit_code = ret;
    return;
  }

  // --- Continue with GUI

  this->installEventFilter(new FractionalRepaintFilter(this));

  QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
  QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

  // launch splash. It deletes itself once its closing fade has run, so it is
  // held through a guarded pointer: the start screen below closes it early,
  // and everything after that must not assume it is still there.
  QPointer<SplashScreen> splash = new SplashScreen();

  // apply style
#ifndef Q_OS_MACOS // it would replace the bundle's icon in the Dock
  this->setWindowIcon(QIcon(this->context.app_settings.global.icon_path.c_str()));
#endif
  apply_global_style(this->get_qapp());
  apply_animation_settings(this->context.app_settings.interface.enable_ui_animations);
  MenuAnimator::install(this->get_qapp());
  FocusNavigator::install(this->get_qapp()); // the arrow keys, and the focus ring
  motion::drive_qt_animations();             // Qt's own animations on the display's clock
  install_native_dialog_polish(this->get_qapp());
  install_color_picker();

  // main window
  this->main_window = new MainWindow();

  // crash-recovery snapshots (GUI mode only: headless runs never edit)
  this->autosave = std::make_unique<AutosaveManager>(
      AutosaveManager::default_directory());
  this->autosave->set_project_json_provider([this]()
                                            { return this->project_file_json(); });
  this->autosave->set_enabled(this->context.app_settings.global.enable_autosave);
  this->autosave->set_interval(
      std::chrono::seconds(this->context.app_settings.global.autosave_interval_s));

  // (after MainWindow creation)
  if (splash)
    splash->show_message("Loading project...");

  // a pending recovery snapshot wins over the command-line file and the
  // example selector: the user has unsaved work to decide about first
  if (!this->offer_recovery())
  {
    std::string fname = "";
    bool        keep_name = false; // project name not kept (examples, default project)

    if (!startup_file.empty())
    {
      if (fs::exists(startup_file))
      {
        fname = fs::absolute(fs::path(startup_file)).lexically_normal().string();
        keep_name = true; // opened as a regular project, saving writes back to it
      }
      else
      {
        Logger::log()->warn("HesiodApplication::HesiodApplication: project file "
                            "requested on the command line does not exist, falling back "
                            "to normal startup: {}",
                            startup_file);
      }
    }

    if (fname.empty() &&
        this->context.app_settings.interface.enable_example_selector_at_startup)
    {
      // the splash gives way to the start screen rather than lingering
      // behind it
      if (splash)
        splash->close();

      std::string           path = this->context.app_settings.global.ready_made_path;
      ExampleSelectorDialog ex_dialog(QString::fromStdString(path));
      ex_dialog.exec();

      // Closing the window is a decision not to open anything, so the app stops
      // rather than dropping the user into a project they never asked for. New
      // Project falls through with an empty filename, which is what starts one.
      if (ex_dialog.outcome() == ExampleSelectorDialog::Outcome::Closed)
      {
        if (splash)
          delete splash.data();
        ::exit(0);
      }

      if (ex_dialog.outcome() == ExampleSelectorDialog::Outcome::OpenFile)
      {
        fname = ex_dialog.selected_file().toStdString();
        keep_name = ex_dialog.selected_is_project();
      }
    }

    this->load_project_model_and_ui(fname, keep_name);

    if (keep_name)
      this->add_recent_file(fname);
  }

  // others
  // The splash's message pumps the event loop here, and the window relies on
  // that: the layout of the freshly shown main window settles before the title
  // bar is set up, so the viewport's toolbar is placed for the size the
  // viewport really has. With the splash already gone (the start screen closes
  // it), the pump has to be asked for.
  if (splash)
    splash->show_message("Opening UI...");
  else
    QApplication::processEvents();

  this->setup_menu_bar();
  this->setup_title_bar();
  this->setup_online();
  this->installEventFilter(new ToolTipBlocker);

  this->notify("Ready");

  if (splash)
    splash->close();
}

HesiodApplication::~HesiodApplication() = default;

void HesiodApplication::rebuild_recent_files_menu()
{
  Logger::log()->trace("HesiodApplication::rebuild_recent_files_menu");

  this->recent_files_menu->clear();

  const std::vector<std::string> recent_files = this->context.app_settings.global
                                                    .recent_files;

  if (recent_files.empty())
  {
    QAction *empty_action = this->recent_files_menu->addAction("(no recent files)");
    empty_action->setEnabled(false);
    return;
  }

  for (const std::string &fname : recent_files)
  {
    QAction *action = this->recent_files_menu->addAction(QString::fromStdString(fname));
    this->connect(action,
                  &QAction::triggered,
                  this,
                  [this, fname]() { this->on_open_recent(fname); });
  }

  this->recent_files_menu->addSeparator();

  QAction *clear_action = this->recent_files_menu->addAction("Clear Recent Files");
  this->connect(clear_action,
                &QAction::triggered,
                this,
                [this]() { this->context.app_settings.global.recent_files.clear(); });
}

void HesiodApplication::add_recent_file(const std::string &fname)
{
  Logger::log()->trace("HesiodApplication::add_recent_file: {}", fname);

  auto &global = this->context.app_settings.global;

  const std::string abs_path = fs::absolute(fs::path(fname)).lexically_normal().string();

  auto &list = global.recent_files;
  list.erase(std::remove(list.begin(), list.end(), abs_path), list.end());
  list.insert(list.begin(), abs_path);

  if (static_cast<int>(list.size()) > global.max_recent_files)
    list.resize(std::max(global.max_recent_files, 0));
}

void HesiodApplication::cleanup()
{
  Logger::log()->trace("HesiodApplication::cleanup");

  // the event loop is pumped below while the model and UI are inconsistent
  AutosaveSuspender suspend_autosave(this->autosave.get());

  // the project on its way out is either saved or explicitly discarded
  if (this->autosave)
    this->autosave->discard();

  // nothing left to compute for it, and not while its interface goes away
  if (this->context.project_model)
    this->context.project_model->get_graph_manager_ref()->get_worker().cancel();

  if (this->project_ui)
    this->project_ui->cleanup();

  if (this->context.project_model)
    this->context.project_model->cleanup();
}

fs::path HesiodApplication::export_base_dir() const
{
  if (this->context.project_model)
  {
    const fs::path project_path = this->context.project_model->get_path();
    if (!project_path.empty())
      return project_path.parent_path();
  }

  // command line (no project UI): where the command was run from
  if (!this->project_ui)
    return fs::path(resolve_launch_path("."));

  const QString docs = QStandardPaths::writableLocation(
      QStandardPaths::DocumentsLocation);
  return fs::path(docs.toStdWString()) / "Hesiod exports";
}

fs::path HesiodApplication::default_bake_dir() const
{
  // next to the project file: <project>.hsd_export
  if (this->context.project_model)
  {
    const fs::path project_path = this->context.project_model->get_path();
    if (!project_path.empty())
    {
      fs::path folder = project_path.filename();
      folder += "_export";
      return project_path.parent_path() / folder;
    }
  }

  // a project without a file: a named folder in Documents rather than one
  // relative to wherever Hesiod happened to be started from
  return this->export_base_dir() / this->project_display_name().toStdWString();
}

void HesiodApplication::step_ui_scale(int direction)
{
  double &scale = this->context.app_settings.interface.ui_scale;

  // 10 % steps, on the 5 % grid the settings use; 0 resets
  const double next = direction == 0
                          ? ui_scale::kDefault
                          : ui_scale::sanitize(
                                std::round((scale + 0.1 * direction) * 20.0) / 20.0);
  if (std::abs(next - scale) < 1e-6)
    return;

  scale = next;
  this->context.save_settings();

  const int percent = int(std::lround(scale * 100.0));
  if (ui_scale::live_apply_supported() && ui_scale::apply_live(scale))
    this->notify(std::format("Interface zoom {} %", percent), 2000);
  else
    this->notify(std::format("Interface zoom {} % (applies after a restart)", percent),
                 4000);
}

QString HesiodApplication::project_display_name() const
{
  if (!this->context.project_model)
    return "Untitled";

  // as the title bar shows it: a project without a file goes by the name the
  // user gave it, if any
  std::string name = this->context.project_model->get_name();
  if (name.empty() && this->context.project_model->get_path().empty())
    name = this->pending_project_name;
  return name.empty() ? QString("Untitled") : QString::fromStdString(name);
}

bool HesiodApplication::confirm_discard_unsaved_changes(const QString &action_title)
{
  if (!this->context.project_model || !this->context.project_model->get_is_dirty())
    return true;

  MessageDialog box(this->main_window,
                    MessageDialog::Kind::Warning,
                    "Save changes before continuing?",
                    QString("\"%1\" has unsaved changes. They will be lost if you "
                            "don't save them.")
                        .arg(this->project_display_name()));
  box.setWindowTitle(action_title);
  QPushButton *discard_button = box.add_button("Don't save", MessageDialog::Role::Danger);
  box.add_button("Cancel", MessageDialog::Role::Secondary, false, true);
  QPushButton *save_button = box.add_button("Save", MessageDialog::Role::Primary, true);
  box.exec();

  if (box.clicked_button() == save_button)
  {
    this->on_save();
    // still dirty means the user backed out of the save-as dialog
    return !this->context.project_model->get_is_dirty();
  }

  return box.clicked_button() == discard_button;
}

BlenderStreamer &HesiodApplication::get_blender_streamer()
{
  return this->blender_streamer;
}

AppContext &HesiodApplication::get_context() { return this->context; }

const AppContext &HesiodApplication::get_context() const { return this->context; }

ProjectUI *HesiodApplication::get_project_ui_ref() { return this->project_ui.get(); }

AutosaveManager *HesiodApplication::get_autosave_manager_ref()
{
  return this->autosave.get();
}

QApplication &HesiodApplication::get_qapp() { return *static_cast<QApplication *>(this); }

bool HesiodApplication::is_headless() const { return this->headless; }

int HesiodApplication::get_exit_code() const { return this->headless_exit_code; }

void HesiodApplication::load_project_model_and_ui(const std::string &fname,
                                                  bool               keep_name)
{
  Logger::log()->trace("HesiodApplication::load_project_model_and_ui: fname [{}]", fname);

  // the event loop is pumped below while the model and UI are inconsistent
  AutosaveSuspender suspend_autosave(this->autosave.get());

  this->notify(std::format("Loading project... {}", fname));

  // a name typed for the previous, never-saved project does not carry over
  this->pending_project_name.clear();

  const std::string actual_fname = fname.empty() ? this->context.app_settings.global
                                                       .default_startup_project_file
                                                 : fname;

  this->cleanup();

  // --- model

  // a missing file must fall back to the blank project too: load_project_model
  // would return without creating a model and the UI would dereference null
  const bool blank_startup = actual_fname.empty() || !fs::exists(actual_fname);
  int        opened_at_1k = 0; // graphs capped by node_editor.open_projects_at_1k

  if (blank_startup)
  {
    if (!actual_fname.empty())
      Logger::log()->warn("HesiodApplication::load_project_model_and_ui: project "
                          "file does not exist, starting with a blank project: {}",
                          actual_fname);

    // no startup file: blank project with a single empty graph, ready to use
    this->context.new_project();

    auto config = std::make_shared<GraphConfig>();
    auto graph = std::make_shared<GraphNode>("graph", config);
    this->context.project_model->get_graph_manager_ref()->add_graph_node(graph, "graph");
  }
  else
  {
    opened_at_1k = this->context.load_project_model(actual_fname);

    auto &error_manager = this->context.get_error_manager();

    if (!this->headless && error_manager.has_errors())
    {
      const auto   &errors = error_manager.get_errors();
      const QString count = errors.size() == 1 ? QString("1 item")
                                               : QString("%1 items").arg(errors.size());
      const QString message = QString("%1 could not be restored. Continue to open the "
                                      "project without them, or cancel to start a blank "
                                      "project instead.")
                                  .arg(count);

      ErrorDialog dialog(
          QString("Some of \"%1\" could not be loaded")
              .arg(QString::fromStdString(fs::path(actual_fname).stem().string())),
          message,
          errors,
          true,
          this->main_window);
      dialog.setWindowTitle("Project loading problems");
      dialog.add_detail("File", QString::fromStdString(actual_fname));

      error_manager.clear();

      if (dialog.exec() == QDialog::Rejected)
      {
        Logger::log()->info("User cancelled loading project after warnings: {}",
                            actual_fname);
        this->load_project_model_and_ui("", false);
        return;
      }
    }
  }

  // --- UI

  // remove first old central widget (if any) so it doesn't linger
  // (main_window is null in headless CLI modes: --snapshot / --inventory)
  if (this->main_window)
  {
    if (QWidget *old = this->main_window->takeCentralWidget())
    {
      old->setParent(nullptr);
      old->deleteLater();
    }
  }

  this->project_ui = std::make_unique<ProjectUI>();

  this->project_ui->initialize(this->context.project_model.get());

  if (!blank_startup)
    this->project_ui->load_ui_state(actual_fname);

  if (this->main_window)
    this->main_window->setCentralWidget(this->project_ui->get_widget());

  // reset other visibility state
  if (blank_startup)
    this->context.app_settings.window.show_graph_manager_widget = false;
  this->project_ui->get_graph_manager_widget_ref()->setVisible(
      this->context.app_settings.window.show_graph_manager_widget);

#if HSD_ENABLE_TEXTURE_DOWNLOADER
  if (this->context.app_settings.interface.enable_texture_downloader)
  {
    this->project_ui->get_texture_downloader_ref()->setVisible(
        this->context.app_settings.window.show_texture_downloader_widget);
  }
#endif

#if HSD_ENABLE_HEIGHTMAPPER
  if (this->context.app_settings.interface.enable_heightmapper_widget)
  {
    this->project_ui->get_heightmapper_widget_ref()->setVisible(
        this->context.app_settings.window.show_heightmapper_widget);
  }
#endif

  if (this->project_ui->get_node_inspector_widget_ref())
  {
    this->project_ui->get_node_inspector_widget_ref()->setVisible(
        this->context.app_settings.window.show_node_inspector);
  }

  // --- connections

  // ProjectUI -> Project
  this->connect(this->project_ui->get_graph_manager_widget_ref(),
                &GraphManagerWidget::has_changed,
                [this]() { this->context.project_model->on_has_changed(); });

  this->connect(this->project_ui->get_graph_manager_widget_ref(),
                &GraphManagerWidget::selected_graph_changed,
                [this](const std::string & /* graph_id */)
                {
                  if (this->main_window)
                  {
                    this->main_window->raise();
                    this->main_window->activateWindow();
                  }
                });

  this->connect(this->project_ui->get_graph_tabs_widget_ref(),
                &GraphTabsWidget::has_changed,
                [this]() { this->context.project_model->on_has_changed(); });

  this->connect(this->project_ui->get_graph_tabs_widget_ref(),
                &GraphTabsWidget::node_library_toggle_requested,
                this,
                &HesiodApplication::on_toggle_node_library_pan);

  // Project -> HesiodApplication
  this->context.project_model->project_name_changed = [this]()
  { this->on_project_name_changed(); };

  this->context.project_model->is_dirty_changed = [this]()
  { this->on_project_name_changed(); };

  this->context.project_model->has_changed = [this]()
  {
    if (this->autosave)
      this->autosave->mark_changed();
  };

  // re-key now: cleanup() reset the model path without firing
  // project_name_changed, so a blank or example project must not keep
  // writing under the previous project's key. The keep_name set_path()
  // below re-keys again to the named file.
  if (this->autosave)
    this->autosave->set_project_path(this->context.project_model->get_path());

  // Project model and UI -> MainWindow
  if (this->main_window)
    this->main_window->setup_connections_with_project();

  // rename whether fname is empty or not
  if (keep_name)
    this->context.project_model->set_path(fname);

  // a project without a file never fires project_name_changed, which left the
  // title bar showing nothing (or the previous project) until the first save
  this->on_project_name_changed();

  // the new graph viewers start in the default mode; keep the current one.
  // A project that saved its own mode wins: its viewers restore it (deferred,
  // in Viewer3D::json_from) through set_viewer_render_type, which also updates
  // viewer_render_type, so this line never puts a stale mode back.
  this->set_viewer_render_type(this->viewer_render_type);

  if (!blank_startup)
    this->context.project_model->get_graph_manager_ref()->update();

  if (opened_at_1k > 0)
    this->notify(std::format("Project loaded at 1K resolution ({} graph{} lowered by "
                             "the application setting). Bake resolution is unchanged.",
                             opened_at_1k,
                             opened_at_1k > 1 ? "s" : ""),
                 8000);
  else
    this->notify("Project loaded successfully.");
}

void HesiodApplication::notify(const std::string &msg, int timeout)
{
  Logger::log()->trace("HesiodApplication::notify: {}", msg);
  if (this->main_window)
    this->main_window->notify(msg, timeout);
}

void HesiodApplication::on_application_settings_action()
{
  Logger::log()->trace("HesiodApplication::on_application_settings_action");

  // the dialog scrolls each section itself and caps its size to the screen
  AppSettingsWindow dialog(this->main_window);
  dialog.exec();
}

void HesiodApplication::on_export_batch()
{
  Logger::log()->trace("HesiodApplication::on_export_batch");

  // --- retrieve export parameters from user

  BakeConfig bake_settings = this->context.project_model->get_bake_config();

  const fs::path   default_dir = this->default_bake_dir();
  BakeConfigDialog dialog(this->context.app_settings.node_editor.max_bake_resolution,
                          bake_settings,
                          QString::fromStdWString(default_dir.wstring()),
                          this->main_window);

  if (dialog.exec() != QDialog::Accepted)
    return;

  bake_settings = dialog.get_bake_settings();

  // keep what was chosen (folder included) with the project straight away: a
  // bake that is canceled or fails returns early and must not forget it
  this->context.project_model->set_bake_config(bake_settings);

  // where this bake writes (UTF-8 in the settings, wide on disk)
  const fs::path bake_dir = bake_settings.export_dir.empty()
                                ? default_dir
                                : fs::path(
                                      QString::fromStdString(bake_settings.export_dir)
                                          .toStdWString());

  // the variant loop pumps the event loop while it touches the model
  AutosaveSuspender suspend_autosave(this->autosave.get());

  Logger::log()->trace("HesiodApplication::on_export_batch: size = {}, nvariants = {}",
                       bake_settings.resolution,
                       bake_settings.nvariants);

  // --- setup export repertory

  this->notify("Baking and exporting...");

  // show batch export progress dialog
  BatchExportProgressDialog progress(this->main_window);
  progress.set_output_folder(QString::fromStdWString(bake_dir.wstring()));
  progress.show();
  QCoreApplication::processEvents();

  for (int k = 0; k < bake_settings.nvariants + 1; ++k)
  {
    const std::string msg = std::format("Baking variants {}/{}...",
                                        k,
                                        bake_settings.nvariants + 1);
    this->notify(msg);

    const std::string variant_name = (k == 0) ? "Base" : ("Variant " + std::to_string(k));
    progress.set_variant(k + 1, bake_settings.nvariants + 1, variant_name);
    QCoreApplication::processEvents(); // render progress dialog

    // the folder chosen in the bake dialog (or the default), a subfolder per
    // extra variant
    fs::path export_path = bake_dir;

    if (k > 0)
      export_path /= "variants_" + std::to_string(k);

    Logger::log()->info("HesiodApplication::on_export_batch: export path: {}",
                        export_path.string());

    // create it
    if (!fs::exists(export_path))
    {
      Logger::log()->trace(
          "HesiodApplication::on_export_batch: creating export repertory {}",
          export_path.string());
      fs::create_directories(export_path);
    }

    // --- save an hesiod file and tweak it

    // save graph node to a temporary file
    fs::path fname = export_path / "hesiod_bake.hsd";
    this->save_project_model_and_ui(fname.string());

    // force auto_export for export nodes and overwrite export paths
    override_export_nodes_settings(fname.string(),
                                   export_path,
                                   static_cast<uint>(k),
                                   bake_settings);

    // --- run

    // populate the scheduled list in topological update order for progress display
    std::vector<NodeExportStatus> scheduled_nodes;
    auto graph_manager_ref = this->context.project_model->get_graph_manager_ref();
    if (graph_manager_ref)
    {
      for (const auto &graph_id : graph_manager_ref->get_graph_order())
      {
        GraphNode *p_graph = graph_manager_ref->get_graph_ref_by_id(graph_id);
        if (!p_graph)
          continue;

        std::vector<std::string> dirty_ids;
        for (const auto &[nid, p_node] : p_graph->get_nodes())
          dirty_ids.push_back(nid);

        std::vector<std::string> sorted_ids = p_graph->topological_sort(dirty_ids);
        for (const auto &nid : sorted_ids)
        {
          BaseNode        *p_base = p_graph->get_node_ref_by_id<BaseNode>(nid);
          NodeExportStatus st;
          st.node_id = graph_id + "/" + nid;
          st.node_label = p_base ? p_base->get_label() : nid;
          st.node_type = p_base ? p_base->get_node_type() : "";
          st.state = NodeComputeState::Pending;
          scheduled_nodes.push_back(st);
        }
      }
    }
    progress.set_node_list(scheduled_nodes);

    // launch worker process for isolated bake execution
    QProcess    worker_process;
    QStringList worker_args;
    worker_args << "-b" << QString::fromStdString(fname.string());

    if (bake_settings.min_memory)
      worker_args << "--min-memory";
    else if (bake_settings.force_distributed)
      worker_args << "--force-distributed";

    worker_args << "--ipc";

    std::string current_node_computing;
    QByteArray  stdout_buffer;

    auto parse_ipc_line = [&progress, &current_node_computing](const QString &line)
    {
      if (line.startsWith("HSD_IPC:NODE_STARTED:"))
      {
        std::string node_id = line.mid(21).trimmed().toStdString();
        current_node_computing = node_id;
        progress.on_node_started(node_id);
      }
      else if (line.startsWith("HSD_IPC:NODE_FINISHED:"))
      {
        QString     rest = line.mid(22).trimmed();
        int         sep = rest.lastIndexOf(':');
        std::string node_id;
        bool        ok = true;
        if (sep != -1)
        {
          node_id = rest.left(sep).toStdString();
          ok = (rest.mid(sep + 1) != "0");
        }
        else
        {
          node_id = rest.toStdString();
        }
        if (current_node_computing == node_id)
          current_node_computing.clear();
        progress.on_node_finished(node_id, ok);
      }
    };

    QObject::connect(&worker_process,
                     &QProcess::readyReadStandardOutput,
                     [&]()
                     {
                       stdout_buffer.append(worker_process.readAllStandardOutput());
                       int newline_pos = -1;
                       while ((newline_pos = stdout_buffer.indexOf('\n')) != -1)
                       {
                         QByteArray line_bytes = stdout_buffer.left(newline_pos);
                         stdout_buffer.remove(0, newline_pos + 1);
                         QString line = QString::fromUtf8(line_bytes).trimmed();
                         if (!line.isEmpty())
                           parse_ipc_line(line);
                       }
                     });

    QObject::connect(&worker_process,
                     &QProcess::readyReadStandardError,
                     [&]()
                     {
                       QByteArray err_bytes = worker_process.readAllStandardError();
                       Logger::log()->warn("Hesiod worker stderr: {}",
                                           err_bytes.toStdString());
                     });

    auto cancel_connection = QObject::connect(
        &progress,
        &BatchExportProgressDialog::request_cancel,
        [&]()
        {
          if (worker_process.state() != QProcess::NotRunning)
          {
            Logger::log()->info("Killing bake worker process on "
                                "user request");
            worker_process.kill();
          }
        });

    worker_process.start(QCoreApplication::applicationFilePath(), worker_args);

    while (worker_process.state() != QProcess::NotRunning)
    {
      worker_process.waitForFinished(100);
      QCoreApplication::processEvents();
    }

    QObject::disconnect(cancel_connection);

    // flush any remaining stdout buffer
    if (!stdout_buffer.isEmpty())
    {
      QString line = QString::fromUtf8(stdout_buffer).trimmed();
      if (!line.isEmpty())
        parse_ipc_line(line);
    }

    // check if user canceled
    if (progress.is_canceled())
    {
      Logger::log()->info("Bake process canceled by user.");
      if (!current_node_computing.empty())
        progress.on_node_finished(current_node_computing, false);

      progress.on_export_canceled();
      progress.exec();
      this->notify("Baking canceled.");
      return;
    }

    // check exit status
    if (worker_process.exitStatus() == QProcess::CrashExit ||
        worker_process.exitCode() != 0)
    {
      Logger::log()->error("Worker process crashed or exited with error code {}.",
                           worker_process.exitCode());
      if (!current_node_computing.empty())
        progress.on_node_finished(current_node_computing, false);

      progress.on_export_failed("Worker process failed during bake execution.");
      progress.exec();
      return;
    }
  }

  progress.set_overall_progress(bake_settings.nvariants + 1, bake_settings.nvariants + 1);
  progress.on_export_finished();
  progress.exec();

  this->notify("Baking and exporting terminated.");
}

void HesiodApplication::on_load()
{
  Logger::log()->trace("HesiodApplication::on_load");

  if (!this->confirm_discard_unsaved_changes("Load"))
    return;

  fs::path path = this->context.project_model->get_path();

  QString load_fname = QFileDialog::getOpenFileName(this->main_window,
                                                    "Load...",
                                                    path.string().c_str(),
                                                    "Hesiod files (*.hsd)");

  if (!load_fname.isNull() && !load_fname.isEmpty())
  {
    this->load_project_model_and_ui(load_fname.toStdString());
    this->add_recent_file(load_fname.toStdString());
  }
}

void HesiodApplication::on_open_recent(const std::string &fname)
{
  Logger::log()->trace("HesiodApplication::on_open_recent: {}", fname);

  if (!fs::exists(fname))
  {
    QMessageBox::warning(
        this->main_window,
        "Open Recent",
        QString("This file no longer exists and has been removed from the list:\n%1")
            .arg(fname.c_str()));

    auto &list = this->context.app_settings.global.recent_files;
    list.erase(std::remove(list.begin(), list.end(), fname), list.end());
    return;
  }

  if (!this->confirm_discard_unsaved_changes("Open Recent"))
    return;

  this->load_project_model_and_ui(fname);
  this->add_recent_file(fname);
}

bool HesiodApplication::offer_recovery()
{
  Logger::log()->trace("HesiodApplication::offer_recovery");

  if (!this->autosave)
    return false;

  for (const AutosaveManager::Entry &entry : this->autosave->scan())
  {
    const QString snapshot = QString::fromStdString(entry.snapshot.string());

    if (!entry.readable)
    {
      MessageDialog box(this->main_window,
                        MessageDialog::Kind::Warning,
                        "Recovery file unreadable",
                        "A crash-recovery snapshot was found but could not be read. "
                        "It can be kept for inspection or deleted.");
      box.add_detail("File", snapshot);
      QPushButton *delete_button = box.add_button("Delete", MessageDialog::Role::Danger);
      box.add_button("Keep", MessageDialog::Role::Primary, true, true);
      box.exec();

      if (box.clicked_button() == delete_button)
      {
        std::error_code ec;
        fs::remove(entry.snapshot, ec);

        if (ec)
          Logger::log()->warn("HesiodApplication::offer_recovery: could not remove {}: "
                              "{}",
                              entry.snapshot.string(),
                              ec.message());

        // a stray temp file from an interrupted write goes with it
        fs::remove(fs::path(entry.snapshot.string() + ".tmp"), ec);
      }
      continue;
    }

    const std::string name = entry.project_path.empty()
                                 ? "Untitled project"
                                 : entry.project_path.stem().string();
    const std::string file = entry.project_path.empty() ? "(never saved)"
                                                        : entry.project_path.string();

    // saved_at is "yyyy-MM-dd_HH-mm-ss"; show it the way people read dates
    QString taken = QString::fromStdString(entry.saved_at);
    {
      const QDateTime when = QDateTime::fromString(taken, "yyyy-MM-dd_HH-mm-ss");
      if (when.isValid())
        taken = when.toString("d MMM yyyy, HH:mm");
    }

    MessageDialog box(this->main_window,
                      MessageDialog::Kind::Restore,
                      "Recover unsaved work?",
                      "Hesiod closed before this work was saved. Restore it to pick "
                      "up where you left off.");
    box.add_detail("Project", QString::fromStdString(name));
    box.add_detail("File", QString::fromStdString(file));
    box.add_detail("Snapshot", taken);
    box.set_footnote("Later keeps the snapshot for the next launch.");
    QPushButton *discard_button = box.add_button("Discard", MessageDialog::Role::Danger);
    box.add_button("Later", MessageDialog::Role::Secondary, false, true);
    QPushButton *restore_button = box.add_button("Restore",
                                                 MessageDialog::Role::Primary,
                                                 true);
    box.exec();

    if (box.clicked_button() == discard_button)
    {
      std::error_code ec;
      fs::remove(entry.snapshot, ec);

      if (ec)
        Logger::log()->warn("HesiodApplication::offer_recovery: could not remove {}: {}",
                            entry.snapshot.string(),
                            ec.message());
      else
        Logger::log()->info("HesiodApplication::offer_recovery: discarded {}",
                            entry.snapshot.string());

      // a stray temp file from an interrupted write goes with it
      fs::remove(fs::path(entry.snapshot.string() + ".tmp"), ec);

      continue;
    }

    if (box.clicked_button() != restore_button)
    {
      // Later: park the snapshot under a deferred name, out of reach of this
      // session's live snapshot, which would otherwise overwrite it on the next
      // tick or delete it on the next save. scan() still lists it and adopt()
      // re-keys it if it is restored later.
      const fs::path parked = AutosaveManager::deferred_path(entry.snapshot);

      if (parked != entry.snapshot)
      {
        std::error_code ec;
        fs::rename(entry.snapshot, parked, ec);

        if (ec)
          Logger::log()->warn("HesiodApplication::offer_recovery: could not park {} as "
                              "{}: {}",
                              entry.snapshot.string(),
                              parked.string(),
                              ec.message());
      }

      continue;
    }

    if (this->restore_snapshot(entry))
      return true;
  }

  return false;
}

bool HesiodApplication::restore_snapshot(const AutosaveManager::Entry &entry)
{
  Logger::log()->info("HesiodApplication::restore_snapshot: {}", entry.snapshot.string());

  try
  {
    this->load_project_model_and_ui(entry.snapshot.string(), /* keep_name */ false);
  }
  catch (const std::exception &e)
  {
    Logger::log()->error("HesiodApplication::restore_snapshot: could not load {}: {}",
                         entry.snapshot.string(),
                         e.what());
    QMessageBox::warning(
        this->main_window,
        "Recover unsaved work",
        QString("The recovery file could not be loaded and has been kept:\n%1\n\n%2")
            .arg(QString::fromStdString(entry.snapshot.string()), e.what()));
    this->load_project_model_and_ui("", false);
    return false;
  }

  if (!entry.project_path.empty())
  {
    this->context.project_model->set_path(entry.project_path);
    this->add_recent_file(entry.project_path.string());
  }

  // recovered work is unsaved by definition; the snapshot becomes this
  // instance's live one and is refreshed on the next tick
  this->context.project_model->set_is_dirty(true);
  this->autosave->adopt(entry.snapshot);
  this->autosave->mark_changed();

  this->notify(std::format("Recovered unsaved work from {}", entry.snapshot.string()));
  return true;
}

void HesiodApplication::on_load_ready_made()
{
  Logger::log()->trace("HesiodApplication::on_load_ready_made");

  if (!this->confirm_discard_unsaved_changes("Open Ready-made Example"))
    return;

  std::string           path = this->context.app_settings.global.ready_made_path;
  ExampleSelectorDialog ex_dialog(QString::fromStdString(path));
  ex_dialog.exec();

  switch (ex_dialog.outcome())
  {
  case ExampleSelectorDialog::Outcome::OpenFile:
  {
    const std::string fname = ex_dialog.selected_file().toStdString();
    const bool        keep_name = ex_dialog.selected_is_project();
    this->load_project_model_and_ui(fname, keep_name);
    if (keep_name)
      this->add_recent_file(fname);
    break;
  }

  case ExampleSelectorDialog::Outcome::NewProject:
    // Reached from the menu bar with a project already open, where this used
    // to close the window and leave that project untouched. An empty filename
    // is what load_project_model_and_ui() treats as a fresh start.
    this->load_project_model_and_ui("", false);
    break;

  case ExampleSelectorDialog::Outcome::Closed:
    // Dismissed from the menu bar, so keep whatever is already open. Only the
    // startup path treats closing as a reason to quit.
    break;
  }
}

void HesiodApplication::on_new()
{
  Logger::log()->trace("HesiodApplication::on_new");

  if (!this->confirm_discard_unsaved_changes("New"))
    return;

  this->cleanup();
  this->load_project_model_and_ui();
}

void HesiodApplication::on_online_help()
{
  QDesktopServices::openUrl(
      QUrl(this->context.app_settings.global.online_help_url.c_str()));
}

void HesiodApplication::on_project_name_changed()
{
  if (this->autosave)
    this->autosave->set_project_path(this->context.project_model->get_path());

  const std::string path = this->context.project_model->get_path().string();
  std::string       name = this->context.project_model->get_name();

  // a project without a file shows the name the user gave it, if any; once it
  // has a file, the file name is the name
  if (path.empty())
  {
    if (name.empty())
      name = this->pending_project_name;
  }
  else
    this->pending_project_name.clear();

  if (this->main_window)
    this->main_window->set_project_title(name,
                                         path,
                                         this->context.project_model->get_is_dirty());
}

void HesiodApplication::on_rename_project()
{
  Logger::log()->trace("HesiodApplication::on_rename_project");

  if (!this->main_window || !this->context.project_model)
    return;

  const fs::path path = this->context.project_model->get_path();
  QString        current = QString::fromStdString(path.empty()
                                               ? this->pending_project_name
                                               : this->context.project_model->get_name());
  if (current.isEmpty())
    current = "Untitled";

  this->main_window->get_title_bar()->begin_title_rename(
      current,
      [this](const QString &text)
      {
        const QString name = text.trimmed();
        if (name.isEmpty())
          return;

        // characters no file system here accepts in a file name
        static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1F])");
        if (name.contains(invalid) || name.endsWith('.') || name.endsWith(' '))
        {
          MessageDialog box(this->main_window,
                            MessageDialog::Kind::Warning,
                            "That name can't be used",
                            "Project names become file names, so they can't contain "
                            "< > : \" / \\ | ? * or end with a dot or a space.");
          box.add_button("OK", MessageDialog::Role::Primary, true, true);
          box.exec();
          return;
        }

        const fs::path old_path = this->context.project_model->get_path();

        // no file yet: remember the name for the first save
        if (old_path.empty())
        {
          this->pending_project_name = name.toStdString();
          this->on_project_name_changed();
          this->notify(std::format("Project named \"{}\". Save it to create {}.hsd.",
                                   this->pending_project_name,
                                   this->pending_project_name));
          return;
        }

        // saved project: rename the file on disk, next to where it is
        const fs::path new_path = old_path.parent_path() / (name.toStdString() + ".hsd");
        if (new_path == old_path)
          return;

        std::error_code ec;
        if (fs::exists(new_path, ec))
        {
          MessageDialog box(this->main_window,
                            MessageDialog::Kind::Warning,
                            "A project with that name already exists",
                            "Pick another name, or move the other file first.");
          box.add_detail("File", QString::fromStdString(new_path.string()));
          box.add_button("OK", MessageDialog::Role::Primary, true, true);
          box.exec();
          return;
        }

        fs::rename(old_path, new_path, ec);
        if (ec)
        {
          MessageDialog box(this->main_window,
                            MessageDialog::Kind::Error,
                            "The project could not be renamed",
                            QString::fromStdString(ec.message()));
          box.add_detail("File", QString::fromStdString(old_path.string()));
          box.add_button("OK", MessageDialog::Role::Primary, true, true);
          box.exec();
          return;
        }

        // the old entry in the recent list points at nothing now
        auto &recent = this->context.app_settings.global.recent_files;
        std::erase(recent, old_path.string());

        this->context.project_model->set_path(new_path);
        this->add_recent_file(new_path.string());
        this->notify(std::format("Renamed to {}", new_path.filename().string()));
      });
}

void HesiodApplication::on_reveal_project()
{
  const fs::path path = this->context.project_model
                            ? this->context.project_model->get_path()
                            : fs::path();
  if (path.empty())
  {
    this->notify("This project has not been saved yet.");
    return;
  }

#ifdef Q_OS_WIN
  // select the file in its folder rather than just opening the folder
  QProcess::startDetached(
      "explorer.exe",
      {"/select,", QDir::toNativeSeparators(QString::fromStdString(path.string()))});
#else
  QDesktopServices::openUrl(
      QUrl::fromLocalFile(QString::fromStdString(path.parent_path().string())));
#endif
}

void HesiodApplication::set_viewer_render_type(int new_type)
{
  this->viewer_render_type = new_type;

  if (this->project_ui && this->project_ui->get_graph_tabs_widget_ref())
    this->project_ui->get_graph_tabs_widget_ref()->set_viewer_render_type(new_type);
}

void HesiodApplication::setup_title_bar()
{
  TitleBar *bar = this->main_window->get_title_bar();

  bar->on_title_clicked = [this](const QPoint &pos) { this->show_project_menu(pos); };
  bar->on_title_rename_requested = [this]() { this->on_rename_project(); };

  // the 2D/3D switch lives on each viewport's toolbar (ViewportControls)
}

void HesiodApplication::setup_online()
{
  Logger::log()->trace("HesiodApplication::setup_online");

  auto *network = new QNetworkAccessManager(this);
  this->updates = new UpdateService(network, this);
  this->crash_reports = new CrashReports(crash::default_directory(), network, this);

  TitleBar *bar = this->main_window->get_title_bar();

  this->update_action = new TitleAction("", "Update available", bar);
  this->update_action->set_emphasized(true);
  this->update_action->hide();
  bar->add_trailing_widget(this->update_action);
  this->connect(this->update_action,
                &QAbstractButton::clicked,
                this,
                &HesiodApplication::show_update_dialog);

  this->discord_action = new TitleAction("discord", "Discord", bar);
  this->discord_action->set_tint_provider(discord_tint);
  this->discord_action->setToolTip("Join the Hesiod community on Discord");
  this->discord_action->setVisible(this->context.app_settings.online.show_discord_button);
  bar->add_trailing_widget(this->discord_action);
  this->connect(this->discord_action,
                &QAbstractButton::clicked,
                this,
                &HesiodApplication::on_open_discord);

  this->connect(this->updates,
                &UpdateService::changed,
                this,
                &HesiodApplication::refresh_update_action);
  this->connect(
      this->updates,
      &UpdateService::check_finished,
      this,
      [this]()
      {
        if (!std::exchange(this->update_check_asked, false))
          return;
        if (this->updates->info())
        {
          this->show_update_dialog();
          return;
        }
        const QString error = this->updates->error();
        MessageDialog box(
            this->main_window,
            error.isEmpty() ? MessageDialog::Kind::Info : MessageDialog::Kind::Warning,
            error.isEmpty() ? "Hesiod is up to date" : "The update check did not work",
            error.isEmpty()
                ? QString("You have the newest version, v%1.")
                      .arg(QString::fromStdString(BuildInfo::current().version))
                : error);
        box.add_button("OK", MessageDialog::Role::Primary, true, true);
        box.exec();
      });

  this->connect(this->crash_reports,
                &CrashReports::sent,
                this,
                [this](int) { this->notify("Crash report sent, thank you", 8000); });
  this->connect(this->crash_reports,
                &CrashReports::send_failed,
                this,
                [this](const QString &)
                {
                  this->notify("The crash report could not be sent now, Hesiod tries "
                               "again at the next start",
                               8000);
                });

  // for sessions that stay open for days
  this->update_timer.setInterval(std::chrono::hours(12));
  this->connect(&this->update_timer,
                &QTimer::timeout,
                this,
                [this]() { this->updates->check(); });
}

void HesiodApplication::apply_online_settings()
{
  if (!this->updates)
    return;
  const auto &online = this->context.app_settings.online;

  if (this->discord_action)
    this->discord_action->setVisible(online.show_discord_button);

  const bool channel_changed = this->updates->set_channel(online.update_channel);
  if (online.check_for_updates)
  {
    const bool was_active = this->update_timer.isActive();
    if (!was_active || channel_changed)
    {
      this->update_timer.start();
      this->updates->check();
    }
  }
  else
    this->update_timer.stop();
}

void HesiodApplication::refresh_update_action()
{
  using State = UpdateService::State;
  const State state = this->updates->state();

  if (!this->update_action || state == State::Checking)
    return;

  // "don't show again" holds until there is a newer version, or until this one is
  // fetched after all (File, Check for Updates still finds it)
  const auto &info = this->updates->info();
  const bool  skipped = info &&
                       info->version == this->context.app_settings.online.skipped_version;
  const bool show = info && (!skipped || state != State::Available);

  this->update_action->setVisible(show);
  this->update_action->setText(state == State::Downloading || state == State::Unpacking
                                   ? "Downloading update"
                               : state == State::Ready ? "Restart to update"
                                                       : "Update available");

  if (show && std::exchange(this->announced_version, info->version) != info->version)
    this->notify("A new version of Hesiod is available: " + info->label, 10000);
}

void HesiodApplication::on_check_for_updates()
{
  using State = UpdateService::State;
  const State state = this->updates->state();

  this->update_check_asked = true;
  if (state == State::Idle || state == State::Available)
    this->updates->check();
  else if (state != State::Checking) // already on its way
  {
    this->update_check_asked = false;
    this->show_update_dialog();
  }
}

void HesiodApplication::show_update_dialog()
{
  if (this->active_update_dialog)
  {
    this->active_update_dialog->raise();
    this->active_update_dialog->activateWindow();
    return;
  }

  if (!this->updates->info())
    return;

  const std::string initial_version = this->updates->info()->version;
  std::string      &skipped = this->context.app_settings.online.skipped_version;

  UpdateDialog dialog(this->updates, skipped == initial_version, this->main_window);
  this->active_update_dialog = &dialog;
  dialog.exec();
  this->active_update_dialog.clear();

  // use the version currently held by the service (may have updated on a re-check)
  if (const auto &current = this->updates->info())
  {
    const std::string &version = current->version;
    if (dialog.skip_requested() != (skipped == version))
    {
      skipped = dialog.skip_requested() ? version : "";
      this->context.save_settings();
      this->refresh_update_action();
    }
  }
  if (!dialog.restart_requested())
    return;

  // asks about unsaved work; a "Cancel" there calls the update off as well
  if (!this->main_window->close())
    return;

  if (!this->updates->start_install())
  {
    MessageDialog box(nullptr,
                      MessageDialog::Kind::Warning,
                      "The update could not be started",
                      "Nothing was changed. Start Hesiod again to go on with the "
                      "version you have.");
    box.add_button("OK", MessageDialog::Role::Primary, true, true);
    box.exec();
  }
  QApplication::quit();
}

void HesiodApplication::report_last_update()
{
  const auto result = update::take_last_result(
      fs::path(QCoreApplication::applicationDirPath().toStdWString()));
  if (!result)
  {
    // downloaded some day and never installed: hundreds of megabytes
    UpdateService::clean_staging(std::chrono::hours(48));
    return;
  }
  UpdateService::clean_staging();

  if (result->ok)
  {
    // dev builds share a version number: their day tells them apart
    const BuildInfo &build = BuildInfo::current();
    this->notify("Hesiod was updated to " + (build.channel == "dev"
                                                 ? "the dev build of " + build.date
                                                 : "v" + build.version),
                 10000);
    return;
  }

  MessageDialog box(this->main_window,
                    MessageDialog::Kind::Warning,
                    "The update was not installed",
                    "The previous version was put back, so you can keep working. You "
                    "can try again with File, Check for Updates.");
  box.add_detail("Reason", QString::fromStdString(result->error));
  box.add_button("OK", MessageDialog::Role::Primary, true, true);
  box.exec();
}

void HesiodApplication::offer_crash_reports()
{
  std::string &mode = this->context.app_settings.online.crash_reports;

  const std::vector<CrashReport> reports = this->crash_reports->pending();
  if (!reports.empty())
  {
    using Choice = CrashReportDialog::Choice;
    Choice      choice = mode == "Always" ? Choice::Send : Choice::DontSend;
    std::string comment;

    if (mode != "Always" && mode != "Never")
    {
      CrashReportDialog dialog(reports, this->main_window);
      dialog.exec();
      choice = dialog.choice();
      comment = dialog.comment();
      if (choice == Choice::Send && dialog.always_send())
      {
        mode = "Always";
        this->context.save_settings();
      }
    }

    for (size_t i = 0; i < reports.size(); ++i)
    {
      if (choice == Choice::Send)
        this->crash_reports->approve(reports[i], i == 0 ? comment : "");
      else if (choice == Choice::DontSend)
        this->crash_reports->discard(reports[i]);
    }
  }

  // also the ones approved earlier that could not go out then
  if (mode != "Never")
    this->crash_reports->send_approved();
}

void HesiodApplication::on_open_discord()
{
  QDesktopServices::openUrl(QUrl(links::discord));
}

void HesiodApplication::show_project_menu(const QPoint &global_pos)
{
  if (!this->main_window || !this->context.project_model)
    return;

  const fs::path path = this->context.project_model->get_path();
  const bool     saved = !path.empty();

  HsdMenu menu("Project", this->main_window);

  // where the project lives, as a heading
  {
    const QFontMetrics fm(menu.font());
    menu.add_header(saved ? fm.elidedText(QDir::toNativeSeparators(
                                              QString::fromStdString(path.string())),
                                          Qt::ElideMiddle,
                                          360)
                          : QString("Not saved yet"));
  }
  menu.addSeparator();

  QAction *rename = menu.addAction("Rename...\tF2");
  menu.addSeparator();

  QAction *save = menu.addAction(HSD_ICON("menu_save"), "Save\tCtrl+S");
  QAction *save_as = menu.addAction(HSD_ICON("menu_save_as"), "Save As...\tCtrl+Shift+S");
  QAction *save_copy = menu.addAction("Save a copy\tCtrl+Alt+S");
  save_copy->setEnabled(saved);
  menu.addSeparator();

#ifdef Q_OS_WIN
  QAction *reveal = menu.addAction("Show in Explorer");
#else
  QAction *reveal = menu.addAction("Show in file manager");
#endif
  reveal->setEnabled(saved);
  QAction *copy_path = menu.addAction("Copy file path");
  copy_path->setEnabled(saved);
  menu.addSeparator();

  QAction *settings = menu.addAction(HSD_ICON("tune"), "Project Settings...");

  // centred under the chip; a click on the chip that closes the menu is not
  // replayed onto it (it would open the menu straight again)
  menu.setNoReplayFor(this->main_window->get_title_bar()->title_chip());
  const QSize size = menu.sizeHint();
  QAction    *chosen = menu.exec(global_pos - QPoint(size.width() / 2, 0));

  if (chosen == rename)
    this->on_rename_project();
  else if (chosen == save)
    this->on_save();
  else if (chosen == save_as)
    this->on_save_as();
  else if (chosen == save_copy)
    this->on_save_copy();
  else if (chosen == reveal)
    this->on_reveal_project();
  else if (chosen == copy_path)
  {
    QGuiApplication::clipboard()->setText(
        QDir::toNativeSeparators(QString::fromStdString(path.string())));
    this->notify("Project path copied to the clipboard.");
  }
  else if (chosen == settings)
    this->on_project_settings();
}

void HesiodApplication::on_project_settings()
{
  auto *dialog = new ProjectSettingsDialog(this->context.project_model.get());
  dialog->exec();
}

void HesiodApplication::on_quit()
{
  Logger::log()->trace("HesiodApplication::on_quit");

  // QApplication::quit() first closes every top-level window (Qt >= 6.1), so
  // the unsaved-changes prompt and the geometry/settings save both run once in
  // MainWindow::closeEvent, which aborts the quit if the user declines.
  QApplication::quit();
}

void HesiodApplication::on_save()
{
  Logger::log()->trace("HesiodApplication::on_save");

  fs::path path = this->context.project_model->get_path();

  if (path.empty())
    this->on_save_as();
  else
  {
    if (this->save_project_model_and_ui(path.string()))
    {
      this->context.project_model->set_path(path);
      this->add_recent_file(path.string());
      if (this->main_window)
        this->main_window->get_title_bar()->flash_saved();
    }
  }
}

void HesiodApplication::on_save_as()
{
  Logger::log()->trace("HesiodApplication::on_save_as");

  fs::path path = this->context.project_model->get_path();

  // a project without a file is offered its given name in Documents
  QString suggested = QString::fromStdString(path.string());
  if (path.empty())
  {
    const QString folder = QStandardPaths::writableLocation(
        QStandardPaths::DocumentsLocation);
    const QString name = this->pending_project_name.empty()
                             ? QString("Untitled")
                             : QString::fromStdString(this->pending_project_name);
    suggested = QDir(folder).filePath(name + ".hsd");
  }

  QString new_fname = QFileDialog::getSaveFileName(this->main_window,
                                                   "Save as...",
                                                   suggested,
                                                   "Hesiod files (*.hsd)");

  if (!new_fname.isNull() && !new_fname.isEmpty())
  {
    fs::path clean_path = fs::path(new_fname.toStdString());
    clean_path = ensure_extension(clean_path, ".hsd");

    Logger::log()->trace("HesiodApplication::on_save_as: clean_path: {}",
                         clean_path.string());

    if (this->save_project_model_and_ui(clean_path.string()))
    {
      this->context.project_model->set_path(clean_path.string());
      this->add_recent_file(clean_path.string());
      if (this->main_window)
        this->main_window->get_title_bar()->flash_saved();
    }
  }
}

void HesiodApplication::on_save_copy()
{
  Logger::log()->trace("HesiodApplication::on_save_copy");

  fs::path path = this->context.project_model->get_path();

  Logger::log()->trace("{}", path.string());

  if (path.empty())
    this->on_save_as();
  else
  {
    fs::path fname = insert_before_extension(path, "_" + timestamp());
    this->save_project_model_and_ui(fname.string());
  }
}

void HesiodApplication::on_toggle_node_library_pan()
{
  bool new_state = !this->context.app_settings.node_editor.show_node_library_pan;
  this->context.app_settings.node_editor.show_node_library_pan = new_state;

  if (this->show_node_library_pan_action)
    this->show_node_library_pan_action->setChecked(new_state);

  if (this->project_ui)
    this->project_ui->get_graph_tabs_widget_ref()->set_show_node_library_pan(new_state);
}

nlohmann::json HesiodApplication::project_file_json() const
{
  nlohmann::json json = this->context.project_model->json_to();

  // UI state travels with the project; there is none in headless modes
  if (this->project_ui)
    json.update(this->project_ui->ui_state_json_to());

  json["Hesiod version"] = "v" + std::to_string(HESIOD_VERSION_MAJOR) + "." +
                           std::to_string(HESIOD_VERSION_MINOR) + "." +
                           std::to_string(HESIOD_VERSION_PATCH);
  json["saved_at"] = timestamp();
  return json;
}

void HesiodApplication::save_backup(const std::string &fname)
{
  Logger::log()->trace("HesiodApplication::save_backup: {}", fname);

  // if the file exists, create a backup
  const std::string fname_ext = ensure_extension(fname, ".hsd").string();

  if (fs::exists(fname_ext))
  {
    fs::path original_path(fname_ext);
    fs::path backup_path = insert_before_extension(original_path, ".bak");

    try
    {
      fs::copy_file(original_path, backup_path, fs::copy_options::overwrite_existing);
      Logger::log()->trace("HesiodApplication::save_backup: backup created: {}",
                           backup_path.string());
    }
    catch (const std::exception &e)
    {
      Logger::log()->error(
          "HesiodApplication::save_backup: failed to create backup for {}: {}",
          fname_ext,
          e.what());
    }
  }
}

bool HesiodApplication::save_project_model_and_ui(const std::string &fname)
{
  Logger::log()->trace("HesiodApplication::save_project_model_and_ui: {}", fname);

  this->notify(std::format("Saving changes..."));

  if (this->context.app_settings.global.save_backup_file)
    this->save_backup(fname);

  // create a copy before saving
  fs::path file_path(fname);

  if (fs::exists(file_path))
  {
    try
    {
      // create a temp folder if it doesn't exist
      fs::path temp_dir = fs::temp_directory_path() / "hesiod_temp";
      fs::create_directories(temp_dir);

      // copy file to temp folder with same filename
      fs::path backup_path = temp_dir / file_path.filename();
      fs::copy_file(file_path, backup_path, fs::copy_options::overwrite_existing);

      Logger::log()->trace("HesiodApplication::save_project_model_and_ui: backup of "
                           "existing file saved to temporary folder: {}",
                           backup_path.string());

      // now delete the existing file
      fs::remove(file_path);
    }
    catch (const std::exception &e)
    {
      Logger::log()->error("HesiodApplication::save_project_model_and_ui: Error handling "
                           "existing file '{}': {}",
                           fname,
                           e.what());
    }
  }

  // proceed with saving
  if (!json_to_file(this->project_file_json(),
                    fname,
                    /* merge_with_existing_content */ true))
  {
    Logger::log()->error("HesiodApplication::save_project_model_and_ui: could not write "
                         "{}",
                         fname);

    // the project stays dirty and keeps its recovery snapshot
    if (this->main_window)
      QMessageBox::warning(this->main_window,
                           "Save",
                           QString("Could not write the project file:\n%1\n\nThe "
                                   "project is still unsaved.")
                               .arg(QString::fromStdString(fname)));

    return false;
  }

  this->context.project_model->set_is_dirty(false);

  // the saved file now holds everything the recovery snapshot did
  if (this->autosave)
    this->autosave->discard();

  this->notify(std::format("Project saved successfully, {}.", fname));
  return true;
}

void HesiodApplication::setup_menu_bar()
{
  Logger::log()->trace("HesiodApplication::setup_menu_bar");

  // --- leftmost Help

  QMenu *help = add_menu(this->main_window->menu_bar(), "");
  help->setIcon(QIcon("data/hesiod_icon.png"));

  auto *quick_help = new QAction("Quick Help", this);
  help->addAction(quick_help);

  auto *online_help = new QAction("Online Help", this);
  online_help->setIcon(HSD_ICON("menu_online_help"));
  help->addAction(online_help);

  auto *discord = new QAction("Join us on Discord", this);
  discord->setIcon(HSD_ICON("discord"));
  help->addAction(discord);

  help->addSeparator();

  auto *about = new QAction("&About", this);
  help->addAction(about);

  // --- file

  HsdMenu *file_menu = add_menu(this->main_window->menu_bar(), "&File");

  auto *new_action = new QAction("New", this);
  new_action->setShortcut(tr("Ctrl+N"));
  new_action->setIcon(HSD_ICON("menu_new"));
  file_menu->addAction(new_action);

  file_menu->addSeparator();

  auto *load_action = new QAction("Open", this);
  load_action->setShortcut(tr("Ctrl+O"));
  file_menu->addAction(load_action);

  this->recent_files_menu = file_menu->add_sub_menu("Open Recent");

  auto *rmade_action = new QAction("Open Ready-made Example", this);
  rmade_action->setIcon(HSD_ICON("menu_example"));
  file_menu->addAction(rmade_action);

  auto *save = new QAction("Save", this);
  save->setShortcut(tr("Ctrl+S"));
  save->setIcon(HSD_ICON("menu_save"));
  file_menu->addAction(save);

  auto *save_as = new QAction("Save As", this);
  save_as->setShortcut(tr("Ctrl+Shift+S"));
  save_as->setIcon(HSD_ICON("menu_save_as"));
  file_menu->addAction(save_as);

  auto *save_copy = new QAction("Save a copy", this);
  save_copy->setShortcut(tr("Ctrl+Alt+S"));
  file_menu->addAction(save_copy);

  file_menu->addSeparator();

  auto *export_batch = new QAction("Bake and Export (High Resolution)", this);
  export_batch->setShortcut(tr("Alt+E"));
  export_batch->setIcon(HSD_ICON("menu_bake_export"));
  file_menu->addAction(export_batch);

  file_menu->addSeparator();

  auto *settings_action = new QAction("Application Settings", this);
  settings_action->setIcon(HSD_ICON("menu_settings"));
  settings_action->setShortcut(tr("Ctrl+,"));
  file_menu->addAction(settings_action);

  auto *check_updates = new QAction("Check for Updates…", this);
  file_menu->addAction(check_updates);

  file_menu->addSeparator();

  auto *quit = new QAction("Quit", this);
  quit->setShortcut(tr("Ctrl+Q"));
  quit->setIcon(HSD_ICON("menu_quit"));
  file_menu->addAction(quit);

  // --- edit

  QMenu *edit_menu = add_menu(this->main_window->menu_bar(), "&Edit");

  QUndoStack *undo_stack = UndoManager::instance().get_stack();
  QAction    *undo_action = undo_stack->createUndoAction(this, tr("&Undo"));
  undo_action->setShortcut(QKeySequence::Undo);
  edit_menu->addAction(undo_action);

  QAction *redo_action = undo_stack->createRedoAction(this, tr("&Redo"));
  redo_action->setShortcuts({QKeySequence::Redo, QKeySequence(tr("Ctrl+Y"))});
  edit_menu->addAction(redo_action);

  // --- project

  QMenu *project_menu = add_menu(this->main_window->menu_bar(), "&Project");

  auto *rename_action = new QAction("Rename...", this);
  rename_action->setShortcut(tr("F2"));
  project_menu->addAction(rename_action);

#ifdef Q_OS_WIN
  auto *reveal_action = new QAction("Show in Explorer", this);
#else
  auto *reveal_action = new QAction("Show in file manager", this);
#endif
  project_menu->addAction(reveal_action);

  project_menu->addSeparator();

  auto *project_settings_action = new QAction("Project Settings", this);
  project_settings_action->setIcon(HSD_ICON("tune"));
  project_menu->addAction(project_settings_action);

  this->connect(rename_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_rename_project);
  this->connect(reveal_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_reveal_project);

  // the reveal entry only makes sense once the project has a file
  this->connect(project_menu,
                &QMenu::aboutToShow,
                this,
                [this, reveal_action]()
                {
                  reveal_action->setEnabled(
                      this->context.project_model &&
                      !this->context.project_model->get_path().empty());
                });

  QMenu *graph_menu = add_menu(this->main_window->menu_bar(), "&Graph");

  auto *new_graph = new QAction("New graph", this);
  new_graph->setIcon(HSD_ICON("menu_new_graph"));
  graph_menu->addAction(new_graph);

  // actions on the graph shown in the editor, named in each entry so the
  // wrong graph cannot be changed by accident
  {
    using Action = GraphTabsWidget::GraphAction;

    graph_menu->addSeparator();
    auto *settings = graph_menu->addAction(HSD_ICON("settings"), "");
    auto *clear = graph_menu->addAction("");
    auto *remove = graph_menu->addAction("");

    auto run = [this](Action action)
    {
      if (GraphTabsWidget *tabs = this->project_ui->get_graph_tabs_widget_ref())
        tabs->run_graph_action(tabs->get_selected_graph_id(), action);
    };
    this->connect(settings,
                  &QAction::triggered,
                  this,
                  [run]() { run(Action::SETTINGS); });
    this->connect(clear, &QAction::triggered, this, [run]() { run(Action::CLEAR); });
    this->connect(remove, &QAction::triggered, this, [run]() { run(Action::REMOVE); });

    this->connect(graph_menu,
                  &QMenu::aboutToShow,
                  this,
                  [this, settings, clear, remove]()
                  {
                    GraphTabsWidget *tabs = this->project_ui->get_graph_tabs_widget_ref();
                    const QString    id = tabs ? QString::fromStdString(
                                                  tabs->get_selected_graph_id())
                                               : QString();

                    settings->setText(QString("Settings of \"%1\"…").arg(id));
                    clear->setText(QString("Clear \"%1\"…").arg(id));
                    remove->setText(QString("Delete \"%1\"…").arg(id));
                    for (QAction *action : {settings, clear, remove})
                      action->setEnabled(!id.isEmpty());
                    remove->setEnabled(!id.isEmpty() && tabs->can_delete_graph());
                  });
  }

  graph_menu->addSeparator();

  auto *reseed = new QAction("Advance Random Seeds", this);
  reseed->setShortcut(tr("Alt+R"));
  graph_menu->addAction(reseed);

  auto *reseed_back = new QAction("Reverse Random Seeds", this);
  reseed_back->setShortcut(tr("Alt+Shift+R"));
  graph_menu->addAction(reseed_back);

  // --- view

  QMenu *view_menu = add_menu(this->main_window->menu_bar(), "&View");

  auto *show_layout_manager = new QAction("Graph Layout Manager", this);
  show_layout_manager->setIcon(HSD_ICON("menu_graph_manager"));
  view_menu->addAction(show_layout_manager);

#if HSD_ENABLE_TEXTURE_DOWNLOADER
  // texture dld
  auto *show_texture_downloader = new QAction("Texture Downloader", this);
  show_texture_downloader->setIcon(HSD_ICON("menu_texture_downloader"));
  if (this->context.app_settings.interface.enable_texture_downloader)
  {
    view_menu->addSeparator();
    view_menu->addAction(show_texture_downloader);
  }
#endif

#if HSD_ENABLE_HEIGHTMAPPER
  auto *show_heightmapper_widget = new QAction("Tangram Heightmapper", this);
  show_heightmapper_widget->setIcon(HSD_ICON("menu_heightmapper"));
  if (this->context.app_settings.interface.enable_heightmapper_widget)
  {
    view_menu->addAction(show_heightmapper_widget);
  }
#endif

  auto *show_node_inspector = new QAction("Node Inspector", this);
  show_node_inspector->setIcon(HSD_ICON("info"));
  view_menu->addAction(show_node_inspector);

  auto *show_biome_library = new QAction("Biome Library", this);
  show_biome_library->setIcon(HSD_ICON("palette"));
  view_menu->addAction(show_biome_library);

  // window entries show their icon at full strength only while it is open
  this->connect(view_menu,
                &QMenu::aboutToShow,
                this,
                [this,
                 show_layout_manager
#if HSD_ENABLE_TEXTURE_DOWNLOADER
                 ,
                 show_texture_downloader
#endif
#if HSD_ENABLE_HEIGHTMAPPER
                 ,
                 show_heightmapper_widget
#endif
                 ,
                 show_node_inspector,
                 show_biome_library]()
                {
                  auto set_icon = [](QAction *action, const char *name, QWidget *window)
                  {
                    QIcon icon = HSD_ICON(name);
                    if (!window || !window->isVisible())
                    {
                      QPixmap faded(64, 64);
                      faded.fill(Qt::transparent);
                      QPainter painter(&faded);
                      painter.setOpacity(0.35);
                      painter.drawPixmap(0, 0, icon.pixmap(64, 64));
                      painter.end();
                      icon = QIcon(faded);
                    }
                    action->setIcon(icon);
                  };
                  set_icon(show_layout_manager,
                           "menu_graph_manager",
                           this->project_ui->get_graph_manager_widget_ref());
#if HSD_ENABLE_TEXTURE_DOWNLOADER
                  set_icon(show_texture_downloader,
                           "menu_texture_downloader",
                           this->project_ui->get_texture_downloader_ref());
#endif
#if HSD_ENABLE_HEIGHTMAPPER
                  set_icon(show_heightmapper_widget,
                           "menu_heightmapper",
                           this->project_ui->get_heightmapper_widget_ref());
#endif
                  set_icon(show_node_inspector,
                           "info",
                           this->project_ui->get_node_inspector_widget_ref());
                  set_icon(show_biome_library,
                           "palette",
                           this->project_ui->get_biome_library_widget_ref());
                });

  view_menu->addSeparator();

  auto *show_viewer_action = new QAction("Show Viewer in Main Window", this);
  show_viewer_action->setCheckable(true);
  {
    bool state = this->context.app_settings.node_editor.show_viewer;
    show_viewer_action->setChecked(state);
    view_menu->addAction(show_viewer_action);
  }

  auto *show_node_settings_pan_action = new QAction("Show Node Settings Panel", this);
  show_node_settings_pan_action->setCheckable(true);
  {
    bool state = this->context.app_settings.node_editor.show_node_settings_pan;
    show_node_settings_pan_action->setChecked(state);
    view_menu->addAction(show_node_settings_pan_action);
  }

  this->show_node_library_pan_action = new QAction("Show Node Library Panel", this);
  this->show_node_library_pan_action->setCheckable(true);
  {
    bool state = this->context.app_settings.node_editor.show_node_library_pan;
    this->show_node_library_pan_action->setChecked(state);
    view_menu->addAction(this->show_node_library_pan_action);
  }

  // interface zoom, the same setting as Application Settings > Interface scale
  view_menu->addSeparator();
  {
    auto *zoom_in = view_menu->addAction("Zoom In");
    zoom_in->setShortcuts({QKeySequence(tr("Ctrl+=")), QKeySequence::ZoomIn});
    auto *zoom_out = view_menu->addAction("Zoom Out");
    zoom_out->setShortcuts({QKeySequence::ZoomOut, QKeySequence(tr("Ctrl+_"))});
    auto *zoom_reset = view_menu->addAction("Reset Zoom");
    zoom_reset->setShortcut(tr("Ctrl+0"));

    this->connect(zoom_in,
                  &QAction::triggered,
                  this,
                  [this]() { this->step_ui_scale(+1); });
    this->connect(zoom_out,
                  &QAction::triggered,
                  this,
                  [this]() { this->step_ui_scale(-1); });
    this->connect(zoom_reset,
                  &QAction::triggered,
                  this,
                  [this]() { this->step_ui_scale(0); });
  }

  // --- connections

  this->connect(new_action, &QAction::triggered, this, &HesiodApplication::on_new);
  this->connect(load_action, &QAction::triggered, this, &HesiodApplication::on_load);
  this->connect(this->recent_files_menu,
                &QMenu::aboutToShow,
                this,
                &HesiodApplication::rebuild_recent_files_menu);
  this->connect(rmade_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_load_ready_made);

  this->connect(save, &QAction::triggered, this, &HesiodApplication::on_save);
  this->connect(save_as, &QAction::triggered, this, &HesiodApplication::on_save_as);
  this->connect(save_copy, &QAction::triggered, this, &HesiodApplication::on_save_copy);
  this->connect(settings_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_application_settings_action);
  this->connect(export_batch,
                &QAction::triggered,
                this,
                &HesiodApplication::on_export_batch);

  this->connect(project_settings_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_project_settings);

  this->connect(quick_help,
                &QAction::triggered,
                this,
                &HesiodApplication::show_quick_help);
  this->connect(online_help,
                &QAction::triggered,
                this,
                &HesiodApplication::on_online_help);
  this->connect(discord, &QAction::triggered, this, &HesiodApplication::on_open_discord);
  this->connect(check_updates,
                &QAction::triggered,
                this,
                &HesiodApplication::on_check_for_updates);
  this->connect(about, &QAction::triggered, this, &HesiodApplication::show_about);

  // quit
  this->connect(quit, &QAction::triggered, this, &HesiodApplication::on_quit);

  // satellite widgets

  this->connect(show_viewer_action,
                &QAction::triggered,
                this,
                [this, show_viewer_action]()
                {
                  bool new_state = !this->context.app_settings.node_editor.show_viewer;
                  this->context.app_settings.node_editor.show_viewer = new_state;
                  show_viewer_action->setChecked(new_state);
                  this->project_ui->get_graph_tabs_widget_ref()->set_show_viewer(
                      new_state);
                });

  this->connect(
      show_node_settings_pan_action,
      &QAction::triggered,
      this,
      [this, show_node_settings_pan_action]()
      {
        bool new_state = !this->context.app_settings.node_editor.show_node_settings_pan;
        this->context.app_settings.node_editor.show_node_settings_pan = new_state;
        show_node_settings_pan_action->setChecked(new_state);
        this->project_ui->get_graph_tabs_widget_ref()->set_show_node_settings_widget(
            new_state);
      });

  this->connect(this->show_node_library_pan_action,
                &QAction::triggered,
                this,
                &HesiodApplication::on_toggle_node_library_pan);

  this->connect(
      show_layout_manager,
      &QAction::triggered,
      this,
      [this, show_layout_manager]()
      {
        bool state = this->project_ui->get_graph_manager_widget_ref()->isVisible();
        this->context.app_settings.window.show_graph_manager_widget = !state;
        this->project_ui->get_graph_manager_widget_ref()->setVisible(!state);
        show_layout_manager->setChecked(!state);
      });

#if HSD_ENABLE_TEXTURE_DOWNLOADER
  if (this->context.app_settings.interface.enable_texture_downloader)
  {
    this->connect(
        show_texture_downloader,
        &QAction::triggered,
        this,
        [this, show_texture_downloader]()
        {
          bool state = this->project_ui->get_texture_downloader_ref()->isVisible();
          this->context.app_settings.window.show_texture_downloader_widget = !state;
          this->project_ui->get_texture_downloader_ref()->setVisible(!state);
          show_texture_downloader->setChecked(!state);
        });
  }
#endif

#if HSD_ENABLE_HEIGHTMAPPER
  if (this->context.app_settings.interface.enable_heightmapper_widget)
  {
    this->connect(
        show_heightmapper_widget,
        &QAction::triggered,
        this,
        [this, show_heightmapper_widget]()
        {
          bool state = this->project_ui->get_heightmapper_widget_ref()->isVisible();
          this->context.app_settings.window.show_heightmapper_widget = !state;
          this->project_ui->get_heightmapper_widget_ref()->setVisible(!state);
          this->project_ui->get_heightmapper_widget_ref()->reload();
          show_heightmapper_widget->setChecked(!state);
        });
  }
#endif

  this->connect(show_node_inspector,
                &QAction::triggered,
                this,
                [this, show_node_inspector]()
                {
                  if (auto *inspector = this->project_ui->get_node_inspector_widget_ref())
                  {
                    bool state = inspector->isVisible();
                    this->context.app_settings.window.show_node_inspector = !state;
                    inspector->setVisible(!state);
                    show_node_inspector->setChecked(!state);
                  }
                });

  this->connect(show_biome_library,
                &QAction::triggered,
                this,
                [this, show_biome_library]()
                {
                  if (auto *lib = this->project_ui->get_biome_library_widget_ref())
                  {
                    const bool state = lib->isVisible();
                    lib->setVisible(!state);
                    if (!state)
                    {
                      lib->raise();
                      lib->activateWindow();
                    }
                    show_biome_library->setChecked(!state);
                  }
                });

  // graphs
  this->connect(
      new_graph,
      &QAction::triggered,
      this,
      [this]()
      { this->project_ui->get_graph_manager_widget_ref()->on_new_graph_request(); });

  this->connect(reseed,
                &QAction::triggered,
                this,
                [this]()
                { this->project_ui->get_graph_manager_widget_ref()->on_reseed(); });

  this->connect(reseed_back,
                &QAction::triggered,
                this,
                [this]()
                { this->project_ui->get_graph_manager_widget_ref()->on_reseed(true); });

  // --- share standard shortcuts with the Graph Manager window

  if (GraphManagerWidget *gmw = this->project_ui->get_graph_manager_widget_ref())
  {
    gmw->addActions({new_action,
                     load_action,
                     save,
                     save_as,
                     save_copy,
                     export_batch,
                     settings_action,
                     quit,
                     undo_action,
                     redo_action,
                     rename_action,
                     reseed,
                     reseed_back});
  }
}

void HesiodApplication::show()
{
  Logger::log()->trace("HesiodApplication::show");
  this->main_window->show();

  // the zoom-to-content deferred while deserializing the project fires before
  // the main window is shown, so it fits against a not-yet-laid-out viewport
  // and the graph can end up off-screen; refit once geometries are final
  QTimer::singleShot(0,
                     this,
                     [this]()
                     {
                       if (this->project_ui &&
                           this->project_ui->get_graph_tabs_widget_ref())
                         this->project_ui->get_graph_tabs_widget_ref()->zoom_to_content();
                     });

  // once the window is there and settled: none of this may delay the start
  QTimer::singleShot(1500,
                     this,
                     [this]()
                     {
                       this->report_last_update();
                       this->offer_crash_reports();
                       this->apply_online_settings();
                     });
}

void HesiodApplication::show_about()
{
  auto *dlg = new AboutDialog();
  dlg->exec();
}

void HesiodApplication::show_quick_help()
{
  Logger::log()->trace("HesiodApplication::show_quick_help");

  std::string html_source = "";

  std::ifstream file(this->context.app_settings.global.quick_start_html_file);
  if (file.is_open())
  {
    std::ostringstream buffer;
    buffer << file.rdbuf(); // read the entire file into the buffer
    html_source = buffer.str();
    file.close();
  }

  DocumentationPopup *popup = new DocumentationPopup("Hesiod Quick Help", html_source);

  popup->setAttribute(Qt::WA_DeleteOnClose);
  popup->show();
}

} // namespace hesiod
