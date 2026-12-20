# Create a small interface target that provides the git version file
add_library(hesiod_git_version INTERFACE)

# --- Get Git tag -------------------------------------------------------------

find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --dirty --always --match "NOT_A_TAG"
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE HESIOD_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
endif()

if(HESIOD_GIT_COMMIT)
    set(HESIOD_GIT_TAG "v${PROJECT_VERSION}-${HESIOD_GIT_COMMIT}")
else()
    set(HESIOD_GIT_TAG "v${PROJECT_VERSION}")
endif()

# --- Generate text file in build tree ----------------------------------------

set(HESIOD_GIT_VERSION_FILE "${CMAKE_BINARY_DIR}/bin/data/git_version.txt")

# Use configure_file so it rewrites only if changed (no recompilation)
configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/git_version.in"
    "${HESIOD_GIT_VERSION_FILE}"
    @ONLY
)

# make a copy
file(COPY "${HESIOD_GIT_VERSION_FILE}"
     DESTINATION "${CMAKE_BINARY_DIR}/data/.")

# --- The same facts for the application itself (see BuildInfo): the update check
# compares them with the builds on the website, crash reports name them.

set(HESIOD_BUILD_COMMIT "")
set(HESIOD_BUILD_DATE "")
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} log -1 --format=%H
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE HESIOD_BUILD_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} log -1 --format=%cs
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE HESIOD_BUILD_DATE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
endif()

set(HESIOD_BUILD_INFO_FILE "${CMAKE_BINARY_DIR}/bin/data/build_info.json")
configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/build_info.json.in"
    "${HESIOD_BUILD_INFO_FILE}"
    @ONLY
)
file(COPY "${HESIOD_BUILD_INFO_FILE}"
     DESTINATION "${CMAKE_BINARY_DIR}/data/.")

# Make the file path available to consumers
target_compile_definitions(
    hesiod_git_version
    INTERFACE
        HESIOD_GIT_VERSION_FILE=\"${HESIOD_GIT_VERSION_FILE}\"
)
