/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <filesystem>

#include <QThreadPool>
#include <QTimer>

#include "gnode/graph_worker.hpp"
#include "hesiod/app/bundle_runtime.hpp"
#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/cli/batch_mode.hpp"
#include "hesiod/gui/project_ui.hpp"
#include "hesiod/gui/widgets/containers/graph_tabs_widget.hpp"
#include "hesiod/gui/widgets/containers/graph_workspace_widget.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/gui/widgets/viewers/viewer_3d.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/graph_manager/graph_manager.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/nodes/post_process.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod::cli
{

int parse_args(args::ArgumentParser &parser,
               int                   argc,
               char                 *argv[],
               std::string          &startup_file)
{
  args::HelpFlag help(parser, "help", "Display this help menu", {'h', "help"});

  args::ValueFlag<std::string> file_flag(parser,
                                         "hsd file",
                                         "Project file (.hsd) to open at startup",
                                         {'f', "file"});

  args::Positional<std::string> file_positional(parser,
                                                "file",
                                                "Project file (.hsd) to open at startup");

  args::Group group(parser,
                    "This group is all exclusive:",
                    args::Group::Validators::DontCare);

  args::Flag snapshot_generation(group, "", "Node snapshot generation", {"snapshot"});

  args::Flag node_inventory(group, "", "Node inventory output", {"inventory"});

  args::Flag check_port_links(group,
                              "check-port-links",
                              "verify drag-to-create port rules",
                              {"check-port-links"});

  args::ValueFlag<std::string> batch(group,
                                     "hsd file",
                                     "Execute Hesiod in batch mode",
                                     {'b', "batch"});

  args::ValueFlag<std::string> preview_screenshot(
      group,
      "hsd file",
      "Render a PNG screenshot of the Preview node in the given .hsd file",
      {"preview-screenshot"});

  args::Group batch_args(group,
                         "batch mode arguments",
                         args::Group::Validators::DontCare);

  args::ValueFlag<glm::ivec2> shape_arg(
      batch_args,
      "shape",
      "Heightmap shape (in pixels), ex. --shape=512,512",
      {"shape"});

  args::ValueFlag<glm::ivec2> tiling_arg(batch_args,
                                         "tiling",
                                         "Heightmap tiling, ex. --tiling=4,4",
                                         {"tiling"});

  args::ValueFlag<float> overlap_arg(
      batch_args,
      "overlap",
      "Tile overlapping ratio (in [0, 1[), ex. --overlap=0.25",
      {"overlap"});

  args::Flag force_distributed_arg(
      batch_args,
      "force-distributed",
      "Force distributed computation for all compute modes (CPU and GPU)",
      {"force-distributed"});

  args::Flag force_sequential_arg(
      batch_args,
      "force-sequential",
      "Force sequential computation for all compute modes (CPU and GPU)",
      {"force-sequential"});

  args::Flag min_memory_arg(batch_args,
                            "min-memory",
                            "Minimal memory footprint mode (storage mode: "
                            "VA_DISK_LRU_STREAM, compute mode: VA_SEQUENTIAL)",
                            {"min-memory", "low-memory"});

  args::Flag ipc_arg(batch_args,
                     "ipc",
                     "Output structured progress IPC messages to stdout",
                     {"ipc"});

  args::ValueFlag<std::string> output_arg(
      batch_args,
      "output",
      "Output PNG file path (for --preview-screenshot)",
      {'o', "output"});

  args::ValueFlag<glm::ivec2> size_arg(batch_args,
                                       "size",
                                       "Screenshot size in pixels, ex. --size=1024,1024",
                                       {"size"});

  args::ValueFlag<std::string> node_id_arg(
      batch_args,
      "node-id",
      "Specific Preview node ID to render (defaults to first Preview node)",
      {"node-id"});

  try
  {
    parser.ParseCLI(argc, argv);

    if (batch)
    {
      run_batch_mode(resolve_launch_path(args::get(batch)),
                     shape_arg ? args::get(shape_arg) : glm::ivec2(0, 0),
                     tiling_arg ? args::get(tiling_arg) : glm::ivec2(0, 0),
                     overlap_arg ? args::get(overlap_arg) : -1.f,
                     force_distributed_arg ? args::get(force_distributed_arg) : false,
                     force_sequential_arg ? args::get(force_sequential_arg) : false,
                     min_memory_arg ? args::get(min_memory_arg) : false,
                     nullptr,
                     nullptr,
                     ipc_arg ? args::get(ipc_arg) : false);
      return 0;
    }
    else if (snapshot_generation)
    {
      run_snapshot_generation();
      return 0;
    }
    else if (node_inventory)
    {
      run_node_inventory();
      return 0;
    }
    else if (check_port_links)
    {
      return hesiod::run_check_port_links();
    }
    else if (preview_screenshot)
    {
      return run_preview_screenshot(resolve_launch_path(args::get(preview_screenshot)),
                                    output_arg ? args::get(output_arg) : "",
                                    size_arg ? args::get(size_arg)
                                             : glm::ivec2(1024, 1024),
                                    node_id_arg ? args::get(node_id_arg) : "",
                                    shape_arg ? args::get(shape_arg) : glm::ivec2(0, 0),
                                    tiling_arg ? args::get(tiling_arg) : glm::ivec2(0, 0),
                                    overlap_arg ? args::get(overlap_arg) : -1.f);
    }

    if (file_flag && file_positional &&
        args::get(file_flag) != args::get(file_positional))
    {
      std::cerr << "Error: conflicting project files requested: positional argument is "
                << "'" << args::get(file_positional) << "' but -f/--file is " << "'"
                << args::get(file_flag) << "'. "
                << "Provide only one of them (or make them identical)." << std::endl;
      return 1;
    }

    if (file_flag)
      startup_file = args::get(file_flag);
    else if (file_positional)
      startup_file = args::get(file_positional);
    startup_file = resolve_launch_path(startup_file);
  }
  catch (const args::Help &help)
  {
    std::cout << parser;
    return 0;
  }

  catch (args::Error &e)
  {
    std::cerr << e.what() << std::endl << parser;
    return 1;
  }

  return -1;
}

void run_batch_mode(const std::string                  &filename,
                    const glm::ivec2                   &shape,
                    const glm::ivec2                   &tiling,
                    float                               overlap,
                    bool                                force_distributed,
                    bool                                force_sequential,
                    bool                                min_memory,
                    const GraphConfig                  *p_input_model_config,
                    std::function<void(GraphManager &)> setup_callbacks,
                    bool                                ipc)
{
  Logger::log()->info("executing Hesiod in batch mode");
  Logger::log()->trace("file: {}", filename);
  Logger::log()->trace("cli shape: {{{}, {}}}", shape.x, shape.y);
  Logger::log()->trace("cli tiling: {{{}, {}}}", tiling.x, tiling.y);
  Logger::log()->trace("cli overlap: {}", overlap);
  Logger::log()->trace("cli force_distributed: {}", force_distributed);
  Logger::log()->trace("cli force_sequential: {}", force_sequential);
  Logger::log()->trace("cli min_memory: {}", min_memory);
  Logger::log()->trace("cli ipc: {}", ipc);

  // define actual computation configuration based on CLI inputs. If
  // nothing is provided, use the configs from the input file but if
  // an input config is provided, this config is used for all the
  // graph nodes.
  hesiod::GraphConfig config;

  // override some parameters on request
  if (p_input_model_config)
  {
    config.cm_cpu.mode = p_input_model_config->cm_cpu.mode;
    config.cm_gpu.mode = p_input_model_config->cm_gpu.mode;
    config.storage_mode = p_input_model_config->storage_mode;

    // force memory release after each node computation
    config.cm_cpu.trim_storage = true;
    config.cm_gpu.trim_storage = true;
    config.cm_single_array.trim_storage = true;
  }
  else
  {
    config.storage_mode = hmap::StorageMode::VA_RAM;
  }

  if (min_memory)
  {
    config.storage_mode = hmap::StorageMode::VA_DISK_LRU_STREAM;
    config.cm_cpu.mode = hmap::ForEachMode::VA_SEQUENTIAL;
    config.cm_gpu.mode = hmap::ForEachMode::VA_SEQUENTIAL;
    Logger::log()->info("minimal memory mode enabled (storage mode: VA_DISK_LRU_STREAM, "
                        "compute mode: VA_SEQUENTIAL)");
  }
  else if (force_distributed)
  {
    config.cm_cpu.mode = hmap::ForEachMode::VA_DISTRIBUTED;
    config.cm_gpu.mode = hmap::ForEachMode::VA_DISTRIBUTED;
    Logger::log()->info(
        "forcing distributed computation for all compute modes (CPU and GPU)");
  }
  else if (force_sequential)
  {
    config.cm_cpu.mode = hmap::ForEachMode::VA_SEQUENTIAL;
    config.cm_gpu.mode = hmap::ForEachMode::VA_SEQUENTIAL;
    Logger::log()->info(
        "forcing sequential computation for all compute modes (CPU and GPU)");
  }

  const bool override_config = (shape.x || shape.y || tiling.x || tiling.y ||
                                overlap >= 0.f);

  if (override_config)
  {
    glm::ivec2 new_shape = (shape.x && shape.y) ? shape : glm::ivec2(1024, 1024);
    glm::ivec2 new_tiling = (tiling.x && tiling.y) ? tiling : glm::ivec2(1, 1);
    float      new_overlap = overlap >= 0.f
                                 ? overlap
                                 : ((config.tiling.x == 1 && config.tiling.y == 1) ? 0.f
                                                                                   : 0.5f);

    config.set_shape(new_shape);
    config.set_tiling(new_tiling);
    config.set_overlap(new_overlap);

    Logger::log()->info("graph configurations will be overriden:");
    Logger::log()->info("compute shape: {{{}, {}}}", config.shape.x, config.shape.y);
    Logger::log()->info("compute tiling: {{{}, {}}}", config.tiling.x, config.tiling.y);
    Logger::log()->info("compute overlap: {}", config.overlap);
  }

  GraphManager graph_manager;

  // load graph structure without running update yet
  nlohmann::json json = json_from_file(filename);
  graph_manager.json_from(json["graph_manager"], override_config ? &config : nullptr);

  // apply batch compute/storage settings and force distributed computation
  for (const auto &graph_id : graph_manager.get_graph_order())
  {
    GraphNode *p_graph = graph_manager.get_graph_ref_by_id(graph_id);
    if (!p_graph)
      continue;

    if (!override_config)
    {
      if (GraphConfig *p_cfg = p_graph->get_config_ref())
      {
        p_cfg->storage_mode = config.storage_mode;
        p_cfg->cm_cpu.trim_storage = config.cm_cpu.trim_storage;
        p_cfg->cm_gpu.trim_storage = config.cm_gpu.trim_storage;
        p_cfg->cm_single_array.trim_storage = config.cm_single_array.trim_storage;
        p_cfg->cm_cpu.mode = config.cm_cpu.mode;
        p_cfg->cm_gpu.mode = config.cm_gpu.mode;
      }
    }

    for (const auto &[node_id, p_node] : p_graph->get_nodes())
    {
      auto p_base = std::dynamic_pointer_cast<BaseNode>(p_node);
      if (!p_base)
        continue;

      for (const auto &[cname, p_container] : p_base->get_meta_group().containers())
      {
        if (p_container)
        {
          if (auto *p_val = p_container->try_value<bool>("use_distributed_computation"))
            *p_val = true;
        }
      }
    }
  }

  if (ipc)
  {
    for (const auto &graph_id : graph_manager.get_graph_order())
    {
      GraphNode *p_graph = graph_manager.get_graph_ref_by_id(graph_id);
      if (!p_graph)
        continue;

      p_graph->compute_started = [graph_id](const std::string &node_id)
      {
        std::cout << "HSD_IPC:NODE_STARTED:" << graph_id << "/" << node_id << std::endl;
      };

      p_graph->compute_finished = [graph_id](const std::string &node_id)
      {
        std::cout << "HSD_IPC:NODE_FINISHED:" << graph_id << "/" << node_id << ":1"
                  << std::endl;
      };
    }
  }

  if (setup_callbacks)
    setup_callbacks(graph_manager);

  graph_manager.update();

  graph_manager.get_worker().finish();

  string_to_file(graph_manager.runtime_info_to_string('|'), "batch.log");
}

void run_node_inventory()
{
  Logger::log()->info("executing Hesiod in node inventory mode");
  hesiod::dump_node_inventory("node_inventory");

  auto config = std::make_shared<hesiod::GraphConfig>();
  hesiod::dump_node_documentation_stub("node_documentation_stub.json", config);

  hesiod::dump_node_settings_screenshots();
}

void run_snapshot_generation()
{
  Logger::log()->info("executing Hesiod in snapshot generation mode");

  std::map<std::string, std::string> inventory = get_node_inventory();

  // TODO hardcoded
  const std::string ex_path = "data/examples/";
  const QSize       size = QSize(512, 512);

  auto *app = static_cast<hesiod::HesiodApplication *>(QCoreApplication::instance());

  AppContext &ctx = app->get_context();
  ctx.save_state();

  // headless: skip GUI-only / OpenGL widgets (3D viewer) when building the graph UI
  ctx.headless = true;

  // strip everything but the node graph from the snapshot: deactivate the node
  // settings pan, the per-graph 3D viewer, the node library panel (so the graph
  // gets the full frame width), and the WebEngine texture downloader.
  ctx.app_settings.node_editor.show_node_settings_pan = false;
  ctx.app_settings.node_editor.show_viewer = false;
  ctx.app_settings.node_editor.show_node_library_pan = false;
  ctx.app_settings.interface.enable_texture_downloader = false;

  for (auto &[node_type, _] : inventory)
  {
    const std::string fname = ex_path + node_type + ".hsd";

    if (std::filesystem::exists(fname))
    {
      Logger::log()->trace("- default file exists: {}", fname);

      // a single broken example (e.g. a stale port name in the .hsd) must not
      // abort the whole batch: log and skip it
      try
      {
        app->load_project_model_and_ui(fname);

        GraphTabsWidget *p_gtw = app->get_project_ui_ref()->get_graph_tabs_widget_ref();

        if (p_gtw)
        {
          QWidget *widget = dynamic_cast<QWidget *>(p_gtw);

          // size the widget to the final render size FIRST, then fit the graph
          // to it: zoom_to_content() must run against the actual 512x512
          // viewport, otherwise the fit is computed at the pre-render size and
          // the graph is cropped (the old "TODO refit" problem).
          widget->setFixedSize(size);
          QCoreApplication::processEvents();

          // the widget tree is never shown in headless mode, so the resize
          // stays pending and child layouts (incl. the graph view viewport)
          // keep their stale pre-load geometry until the first render. grab()
          // flushes pending resize/layout the same way render() does, so the
          // viewport has its final size before the fit is computed.
          widget->grab();

          p_gtw->zoom_to_content();
          QCoreApplication::processEvents();

          render_widget_screenshot(widget, node_type + "_hsd_example.png", size);

          QCoreApplication::processEvents();

          // to avoid Qt panicking...
          QEventLoop loop;
          QTimer::singleShot(50, &loop, &QEventLoop::quit);
          loop.exec();
        }
      }
      catch (const std::exception &e)
      {
        Logger::log()->error("snapshot generation failed for '{}', skipping: {}",
                             fname,
                             e.what());
      }
    }
  }

  ctx.restore_state();
}

int run_preview_screenshot(const std::string &filename,
                           const std::string &output_path,
                           const glm::ivec2  &size,
                           const std::string &node_id,
                           const glm::ivec2  &shape,
                           const glm::ivec2  &tiling,
                           float              overlap)
{
  Logger::log()->info("executing Hesiod in preview screenshot mode");
  Logger::log()->trace("file: {}", filename);

  if (!std::filesystem::exists(filename))
  {
    Logger::log()->error("run_preview_screenshot: file does not exist: {}", filename);
    return 1;
  }

  std::string out_file = output_path;
  if (out_file.empty())
    out_file = std::filesystem::path(filename).stem().string() + "_preview.png";

  auto *app = static_cast<hesiod::HesiodApplication *>(QCoreApplication::instance());

  AppContext &ctx = app->get_context();
  ctx.save_state();

  // skip embedded workspace Viewer3D (its uninitialized RenderWidget would call
  // initializeOpenGLFunctions() without a current GL context during shutdown)
  ctx.headless = true;
  ctx.app_settings.node_editor.show_node_settings_pan = false;
  ctx.app_settings.node_editor.show_viewer = false;
  ctx.app_settings.node_editor.show_node_library_pan = false;
  ctx.app_settings.interface.enable_texture_downloader = false;

  app->load_project_model_and_ui(filename);

  // apply optional shape/tiling/overlap overrides if requested
  if (shape.x || shape.y || tiling.x || tiling.y || overlap >= 0.f)
  {
    if (ctx.project_model)
    {
      if (auto *p_gm = ctx.project_model->get_graph_manager_ref())
      {
        for (const auto &gid : p_gm->get_graph_order())
        {
          GraphNode *p_graph = p_gm->get_graph_ref_by_id(gid);
          if (!p_graph)
            continue;
          if (GraphConfig *p_cfg = p_graph->get_config_ref())
          {
            GraphConfig new_cfg = *p_cfg;

            if (shape.x && shape.y)
              new_cfg.set_shape(shape);
            if (tiling.x && tiling.y)
              new_cfg.set_tiling(tiling);
            if (overlap >= 0.f)
              new_cfg.set_overlap(overlap);

            p_graph->change_config_values(new_cfg);
          }
        }
        p_gm->get_worker().finish();
      }
    }
  }
  else
  {
    if (ctx.project_model)
    {
      if (auto *p_gm = ctx.project_model->get_graph_manager_ref())
        p_gm->get_worker().finish();
    }
  }

  QCoreApplication::processEvents();

  // locate the Preview node and its graph
  std::string target_graph_id;
  std::string target_node_id = node_id;
  if (ctx.project_model)
  {
    if (auto *p_gm = ctx.project_model->get_graph_manager_ref())
    {
      for (const auto &gid : p_gm->get_graph_order())
      {
        GraphNode *p_graph = p_gm->get_graph_ref_by_id(gid);
        if (!p_graph)
          continue;
        for (const auto &[nid, p_node] : p_graph->get_nodes())
        {
          auto p_base = std::dynamic_pointer_cast<BaseNode>(p_node);
          if (!p_base)
            continue;
          if (target_node_id.empty() && p_base->get_label() == "Preview")
          {
            target_node_id = nid;
            target_graph_id = gid;
            break;
          }
          if (!target_node_id.empty() && nid == target_node_id)
          {
            target_graph_id = gid;
            break;
          }
        }
        if (!target_graph_id.empty())
          break;
      }
    }
  }

  if (target_node_id.empty() || target_graph_id.empty())
  {
    Logger::log()->error("run_preview_screenshot: no Preview node found in {}", filename);
    ctx.restore_state();
    return 1;
  }

  GraphTabsWidget *p_gtw = app->get_project_ui_ref()->get_graph_tabs_widget_ref();
  if (!p_gtw)
  {
    Logger::log()->error("run_preview_screenshot: GraphTabsWidget is null");
    ctx.restore_state();
    return 1;
  }

  auto *workspace = p_gtw->get_workspace_widget(target_graph_id);
  if (!workspace || !workspace->get_graph_node_widget())
  {
    Logger::log()->error("run_preview_screenshot: GraphWorkspaceWidget not available");
    ctx.restore_state();
    return 1;
  }

  // --- Render Preview node in a top-level Viewer3D

  QImage img;
  {
    // use a top-level viewer so isVisible() is true (Viewer::set_current_node_id
    // and Viewer3D::update_renderer skip updates when ancestor widgets are hidden)
    Viewer3D standalone_viewer(workspace->get_graph_node_widget(), nullptr);
    standalone_viewer.setAttribute(Qt::WA_DontShowOnScreen, true);

    qtr::RenderWidget *renderer = standalone_viewer.get_renderer_ref();
    if (!renderer)
    {
      Logger::log()->error("run_preview_screenshot: RenderWidget is null");
      ctx.restore_state();
      return 1;
    }

    standalone_viewer.resize(size.x, size.y);
    renderer->setFixedSize(size.x, size.y);
    standalone_viewer.show();
    QCoreApplication::processEvents();

    // force OpenGL context initialization before restoring settings and meshes
    renderer->grabFramebuffer();

    // restore saved camera, lighting, skybox, and port bindings from project JSON
    const nlohmann::json project_json = json_from_file(filename);
    if (project_json.contains("graph_tabs_widget") &&
        project_json["graph_tabs_widget"].contains("graph_node_widgets") &&
        project_json["graph_tabs_widget"]["graph_node_widgets"].contains(target_graph_id))
    {
      const auto &graph_ui_json = project_json["graph_tabs_widget"]["graph_node_widgets"]
                                              [target_graph_id];

      std::string viewer_key;
      if (graph_ui_json.contains("graph_workspace_widget.viewer3d"))
        viewer_key = "graph_workspace_widget.viewer3d";
      else if (graph_ui_json.contains("graph_editor_widget.viewer3d"))
        viewer_key = "graph_editor_widget.viewer3d";

      if (!viewer_key.empty())
      {
        nlohmann::json viewer_json = graph_ui_json[viewer_key];
        viewer_json["current_node_id"] = "";
        standalone_viewer.json_from(viewer_json);
      }
    }

    standalone_viewer.resize(size.x, size.y);
    renderer->setFixedSize(size.x, size.y);
    QCoreApplication::processEvents();

    // bind the Preview node and wait for asynchronous heightmap mesh construction
    standalone_viewer.set_current_node_id(target_node_id);
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    renderer->update();
    QCoreApplication::processEvents();

    img = renderer->grabFramebuffer();
  }
  if (img.isNull() || !img.save(QString::fromStdString(out_file)))
  {
    Logger::log()->error("run_preview_screenshot: failed to save screenshot to {}",
                         out_file);
    ctx.restore_state();
    return 1;
  }

  Logger::log()->info("preview screenshot saved to: {}", out_file);
  ctx.restore_state();
  return 0;
}

} // namespace hesiod::cli
