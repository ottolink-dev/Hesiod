project(hesiod LANGUAGES CXX)

# ------------------------------
# Qt6 setup
# ------------------------------
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOMOC_VERBOSE ON)

# ------------------------------
# Source files
# ------------------------------
file(GLOB_RECURSE HESIOD_GUI_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp)
file(GLOB_RECURSE HESIOD_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)

if(HESIOD_MINIMAL_NODE_SET)
  # option for a minimal set of nodes for quick compile time when tempering with
  # node architecture
  set(NODES_FCT_DIR
      "${CMAKE_CURRENT_SOURCE_DIR}/src/model/nodes/nodes_function")

  file(GLOB ALL_NODE_SOURCES "${NODES_FCT_DIR}/*.cpp")
  set(MINIMAL_NODE_SET_SOURCES
      "${NODES_FCT_DIR}/blender_bridge.cpp"
      "${NODES_FCT_DIR}/broadcast.cpp"
      "${NODES_FCT_DIR}/debug.cpp"
      "${NODES_FCT_DIR}/flooding_uniform_level.cpp"
      "${NODES_FCT_DIR}/gabor_wave_fbm.cpp"
      "${NODES_FCT_DIR}/gain.cpp"
      "${NODES_FCT_DIR}/hydraulic_stream_log.cpp"
      "${NODES_FCT_DIR}/export_heightmap.cpp"
      "${NODES_FCT_DIR}/coherent_noise.cpp"
      "${NODES_FCT_DIR}/preview.cpp"
      "${NODES_FCT_DIR}/receive.cpp"
      "${NODES_FCT_DIR}/smooth_cpulse.cpp"
      "${NODES_FCT_DIR}/thru.cpp"
      "${NODES_FCT_DIR}/toggle.cpp")

  set(COMPLENTARY_NODE_SOURCES ${ALL_NODE_SOURCES})
  foreach(f ${MINIMAL_NODE_SET_SOURCES})
    list(REMOVE_ITEM COMPLENTARY_NODE_SOURCES ${f})
  endforeach()

  foreach(f ${COMPLENTARY_NODE_SOURCES})
    list(REMOVE_ITEM HESIOD_SOURCES ${f})
  endforeach()
endif()

# ------------------------------
# Executable
# ------------------------------
# Share the application implementation with integration tests; compile it once.
add_library(hesiod_core OBJECT ${HESIOD_SOURCES} ${HESIOD_GUI_INCLUDES})
add_executable(${PROJECT_NAME} app/main.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE hesiod_core)
if(APPLE)
  set_target_properties(
    ${PROJECT_NAME}
    PROPERTIES MACOSX_BUNDLE TRUE
               OUTPUT_NAME Hesiod
               MACOSX_BUNDLE_GUI_IDENTIFIER com.hesiodengine.Hesiod
               MACOSX_BUNDLE_BUNDLE_NAME Hesiod
               MACOSX_BUNDLE_BUNDLE_VERSION "${hesiod-root_VERSION}"
               MACOSX_BUNDLE_SHORT_VERSION_STRING "${hesiod-root_VERSION}")
  add_custom_command(
    TARGET ${PROJECT_NAME}
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${EXECUTABLE_OUTPUT_PATH}/data"
            "$<TARGET_BUNDLE_CONTENT_DIR:${PROJECT_NAME}>/Resources/data"
    VERBATIM)
endif()

# ------------------------------
# Include directories
# ------------------------------
target_include_directories(
  hesiod_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_BINARY_DIR}/include
         ${OPENGL_INCLUDE_DIRS} ${GLEW_INCLUDE_DIRS} ${GLUT_INCLUDE_DIRS})

# ------------------------------
# Compiler features
# ------------------------------
target_compile_features(hesiod_core PUBLIC cxx_std_20)

# ------------------------------
# Link libraries
# ------------------------------
target_link_libraries(
  hesiod_core
  PUBLIC hesiod_options
         hesiod_tracy
         hesiod_platform
         hesiod_qt_logging
         hesiod_git_version
         args
         spdlog::spdlog
         nlohmann_json::nlohmann_json
         highmap
         gnode
         gnodegui
         meta
         meta_qt
         Qt6::Core
         Qt6::Network
         Qt6::OpenGL
         Qt6::Widgets
         Qt6::OpenGLWidgets
         Qt6::WebEngineWidgets
         qterrain-renderer
         qtexture_downloader
         ZLIB::ZLIB)

# custom window chrome (frameless main window with native snap / resize)
if(WIN32)
  target_link_libraries(hesiod_core PUBLIC dwmapi)
endif()

# dladdr, for the stack in crash reports
if(UNIX)
  target_link_libraries(hesiod_core PUBLIC ${CMAKE_DL_LIBS})
endif()

# bin/hesiod.map: the names behind the addresses in a crash report
# (scripts/symbolise_crash.py). Kept by the release workflows, not shipped.
if(MSVC)
  target_link_options(${PROJECT_NAME} PRIVATE /MAP)
endif()

# live interface scaling (ui_scale::apply_live) needs Qt's private high-DPI API;
# without it the scale setting falls back to applying on restart
find_package(Qt6 QUIET COMPONENTS GuiPrivate)
if(TARGET Qt6::GuiPrivate)
  target_link_libraries(hesiod_core PUBLIC Qt6::GuiPrivate)
  target_compile_definitions(hesiod_core PUBLIC HSD_LIVE_UI_SCALE=1)
  message(STATUS "Hesiod: live interface scaling enabled (Qt6::GuiPrivate)")
else()
  message(
    STATUS
      "Hesiod: Qt6::GuiPrivate not found, interface scale applies on restart")
endif()

if(HESIOD_ENABLE_TEXTURE_DOWNLOADER)
  target_compile_definitions(hesiod_core PUBLIC HSD_ENABLE_TEXTURE_DOWNLOADER=1)
endif()

if(HESIOD_ENABLE_HEIGHTMAPPER)
  target_compile_definitions(hesiod_core PUBLIC HSD_ENABLE_HEIGHTMAPPER=1)
endif()

# ------------------------------
# Precompiled Headers (PCH)
# ------------------------------
if(HESIOD_ENABLE_PCH)
  message(STATUS "Precompiled Headers (PCH) enabled for target hesiod_core")
  target_precompile_headers(
    hesiod_core
    PRIVATE
    <vector>
    <string>
    <memory>
    <cmath>
    <functional>
    <algorithm>
    <map>
    <unordered_map>
    <iostream>
    <spdlog/spdlog.h>
    <nlohmann/json.hpp>
    <QString>
    <QWidget>
    <QObject>
    <QPainter>
    <QPoint>
    <QColor>)
endif()

# ------------------------------
# Copy data folder
# ------------------------------
file(COPY ${CMAKE_SOURCE_DIR}/Hesiod/data
     DESTINATION ${EXECUTABLE_OUTPUT_PATH}/.)

file(COPY ${CMAKE_SOURCE_DIR}/Hesiod/data
     DESTINATION ${EXECUTABLE_OUTPUT_PATH}/../.)

# ------------------------------
# Build information messages
# ------------------------------
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

if(HESIOD_ENABLE_TESTS)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  add_library(test_model_headers OBJECT
              ${CMAKE_SOURCE_DIR}/tests/model/model_headers.cpp)
  set_target_properties(test_model_headers PROPERTIES AUTOMOC OFF)
  target_include_directories(test_model_headers
                             PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(test_model_headers PRIVATE gnode highmap meta)
  target_compile_features(test_model_headers PRIVATE cxx_std_20)

  add_executable(test_graph_editor
                 ${CMAKE_SOURCE_DIR}/tests/gui/test_graph_editor.cpp)
  add_dependencies(test_graph_editor test_model_headers)
  target_link_libraries(test_graph_editor PRIVATE hesiod_core Qt6::Test)
  add_test(NAME graph_editor COMMAND test_graph_editor)
  set_tests_properties(
    graph_editor PROPERTIES WORKING_DIRECTORY ${EXECUTABLE_OUTPUT_PATH}
                            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(profile_highmap
                 ${CMAKE_SOURCE_DIR}/tests/profiling/highmap_workload.cpp)
  set_target_properties(profile_highmap PROPERTIES AUTOMOC OFF)
  target_compile_features(profile_highmap PRIVATE cxx_std_20)
  target_include_directories(profile_highmap
                             PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(profile_highmap PRIVATE highmap hesiod_tracy)
  add_test(NAME profiling_highmap COMMAND profile_highmap)

  # Explicit desktop workload; requires a real OpenGL display, not offscreen
  # CTest.
  add_executable(profile_viewer
                 ${CMAKE_SOURCE_DIR}/tests/gui/profile_viewer.cpp)
  target_link_libraries(profile_viewer PRIVATE hesiod_core Qt6::Test)

  add_executable(test_autosave ${CMAKE_SOURCE_DIR}/tests/gui/test_autosave.cpp)
  add_dependencies(test_autosave test_model_headers)
  target_link_libraries(test_autosave PRIVATE hesiod_core Qt6::Test)
  add_test(NAME autosave COMMAND test_autosave)
  set_tests_properties(
    autosave PROPERTIES WORKING_DIRECTORY ${EXECUTABLE_OUTPUT_PATH} ENVIRONMENT
                        "QT_QPA_PLATFORM=offscreen")

  add_executable(test_online ${CMAKE_SOURCE_DIR}/tests/app/test_online.cpp)
  target_link_libraries(test_online PRIVATE hesiod_core Qt6::Test)
  add_test(NAME online COMMAND test_online)
  set_tests_properties(
    online PROPERTIES WORKING_DIRECTORY ${EXECUTABLE_OUTPUT_PATH} ENVIRONMENT
                      "QT_QPA_PLATFORM=offscreen")

  add_executable(test_brush_storage
                 ${CMAKE_SOURCE_DIR}/tests/model/test_brush_storage.cpp)
  target_link_libraries(test_brush_storage PRIVATE hesiod_core Qt6::Test)
  add_test(NAME brush_storage COMMAND test_brush_storage)
  set_tests_properties(
    brush_storage PROPERTIES WORKING_DIRECTORY ${EXECUTABLE_OUTPUT_PATH}
                             ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_wild_guess_view_param
                 ${CMAKE_SOURCE_DIR}/tests/gui/test_wild_guess_view_param.cpp)
  target_link_libraries(test_wild_guess_view_param PRIVATE hesiod_core
                                                           Qt6::Test)
  add_test(NAME wild_guess_view_param COMMAND test_wild_guess_view_param)
  set_tests_properties(
    wild_guess_view_param
    PROPERTIES WORKING_DIRECTORY ${EXECUTABLE_OUTPUT_PATH} ENVIRONMENT
               "QT_QPA_PLATFORM=offscreen")
endif()
