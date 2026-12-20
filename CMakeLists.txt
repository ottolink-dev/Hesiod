cmake_minimum_required(VERSION 3.12)
project(hesiod-root VERSION 0.6.0)

set(EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR}/bin)

# Version info
add_compile_definitions(
  HESIOD_VERSION_MAJOR=${hesiod-root_VERSION_MAJOR}
  HESIOD_VERSION_MINOR=${hesiod-root_VERSION_MINOR}
  HESIOD_VERSION_PATCH=${hesiod-root_VERSION_PATCH}
  $<$<CONFIG:Release,RelWithDebInfo>:RELEASE_BUILD>
  $<$<CONFIG:Debug>:DEBUG_BUILD>)

# ------------------------------
# Options
# ------------------------------
if(UNIX AND NOT APPLE)
  set(HESIOD_APPIMAGE_DEFAULT ON)
else()
  set(HESIOD_APPIMAGE_DEFAULT OFF)
endif()
option(HESIOD_ENABLE_GENERATE_APP_IMAGE "Enable AppImage generation"
       ${HESIOD_APPIMAGE_DEFAULT})

option(HESIOD_ENABLE_UI_TESTS
       "Build the interface scale / node palette regression tests" ON)

option(HESIOD_MINIMAL_NODE_SET
       "Use a minimal set of nodes (ADVANCED DEV ONLY!!!)" OFF)

option(HESIOD_ENABLE_TESTS "Build Hesiod integration tests" OFF)
if(HESIOD_ENABLE_TESTS)
  enable_testing()
endif()

option(HESIOD_ENABLE_LTO "Enable LTO and unused-function detection" OFF)
option(HESIOD_UNUSED_FUNCTIONS "Detect unused static functions" OFF)
option(HESIOD_PROFILE_BUILD "Enable build time profiling (-ftime-trace)" OFF)
option(HESIOD_ENABLE_PCH "Enable Precompiled Headers (PCH)" OFF)

option(HESIOD_ENABLE_TEXTURE_DOWNLOADER "Enable Texture Downloader in UI" OFF)
option(HESIOD_ENABLE_HEIGHTMAPPER "Enable Tangram Heightmapper in UI" OFF)

# Which updates a build follows unless its user chooses otherwise: "stable" for
# tagged releases, "dev" for everything else.
set(HESIOD_RELEASE_CHANNEL
    "dev"
    CACHE STRING "Update channel of this build (stable or dev)")
set_property(CACHE HESIOD_RELEASE_CHANNEL PROPERTY STRINGS stable dev)

# ------------------------------
# Modules
# ------------------------------
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(HesiodCompilerOptions)
include(HesiodPlatform)
include(HesiodQtLoggingRules)
include(HesiodGitVersion)
include(HesiodTracy)

# ------------------------------
# Dependencies
# ------------------------------
find_package(spdlog REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network OpenGL OpenGLWidgets
                                     WebEngineWidgets)
find_package(nlohmann_json REQUIRED)
find_package(ZLIB REQUIRED)

add_compile_definitions(
  CL_HPP_MINIMUM_OPENCL_VERSION=120 CL_HPP_TARGET_OPENCL_VERSION=120
  HSD_DEFAULT_GPU_MODE=true)

# ------------------------------
# Status output
# ------------------------------
message(STATUS "┌─ Hesiod configuration ──────────────")
message(
  STATUS
    "│ HESIOD_ENABLE_GENERATE_APP_IMAGE:   ${HESIOD_ENABLE_GENERATE_APP_IMAGE}")
message(
  STATUS "│ HESIOD_MINIMAL_NODE_SET:            ${HESIOD_MINIMAL_NODE_SET}")
message(STATUS "│ HESIOD_ENABLE_LTO:                  ${HESIOD_ENABLE_LTO}")
message(
  STATUS "│ HESIOD_UNUSED_FUNCTIONS:            ${HESIOD_UNUSED_FUNCTIONS}")
message(STATUS "│ HESIOD_PROFILE_BUILD:               ${HESIOD_PROFILE_BUILD}")
message(STATUS "│ HESIOD_ENABLE_PCH:                  ${HESIOD_ENABLE_PCH}")
message(
  STATUS
    "│ HESIOD_ENABLE_TEXTURE_DOWNLOADER:   ${HESIOD_ENABLE_TEXTURE_DOWNLOADER}")
message(
  STATUS "│ HESIOD_ENABLE_HEIGHTMAPPER:         ${HESIOD_ENABLE_HEIGHTMAPPER}")
message(STATUS "│ CMAKE_BUILD_TYPE:                   ${CMAKE_BUILD_TYPE}")
message(STATUS "│ CMAKE_CXX_COMPILER_ID:              ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "│ Qt6_VERSION:                        ${Qt6_VERSION}")
message(STATUS "│ Qt6_DIR:                            ${Qt6_DIR}")
message(STATUS "└─────────────────────────────────────")

# ------------------------------
# Subdirectories
# ------------------------------
add_subdirectory(external)
add_subdirectory(Hesiod)
add_subdirectory(bridges)

if(HESIOD_ENABLE_UI_TESTS)
  add_subdirectory(tests)
endif()

if(HESIOD_ENABLE_GENERATE_APP_IMAGE)
  add_subdirectory(scripts/generate_appimage)
endif()
