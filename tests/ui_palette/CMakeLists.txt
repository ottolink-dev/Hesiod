# Regression tests for the interface scale and the node palette sidebar.
#
# Linked against hesiod_core like the integration tests under Hesiod/, rather
# than built from a hand-picked list of sources: the sidebar now draws through
# the shared motion clock, the node_palette/ widgets and gui_utils, and a
# hand-kept list fell behind the application and broke the link. The tests
# still construct only the widgets under test (no HesiodApplication, no
# OpenCL, no node registry), so they cannot depend on a running application
# context. Run with QT_QPA_PLATFORM=offscreen to keep the windows off screen.

set(TARGET hesiod_ui_palette_test)

add_executable(${TARGET} main.cpp)

find_package(Qt6 REQUIRED COMPONENTS Test)

target_link_libraries(${TARGET} PRIVATE hesiod_core Qt6::Test)
