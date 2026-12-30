add_custom_target(
  houdini_bridge_zip
  COMMAND ${CMAKE_COMMAND} -E tar cf "${CMAKE_CURRENT_SOURCE_DIR}/hesiod_houdini_receiver.zip" --format=zip hesiod_houdini_receiver.py hesiod.json README.md
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
  COMMENT "Generating Houdini bridge package zip: hesiod_houdini_receiver.zip"
)
