# One file list for standalone builds and the Linux install tree. The runtime
# imports scripts and web/image-set.cjs relative to the CLI modules.
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT CMAKE_SCRIPT_MODE_FILE)
  set(track_changes CONFIGURE_DEPENDS)
endif()
file(GLOB cli_modules ${track_changes} RELATIVE "${root}" "${root}/cli/*.mjs")
file(GLOB_RECURSE cli_skills ${track_changes} RELATIVE "${root}" "${root}/skills/*")
set(cli_runtime_files ${cli_modules} ${cli_skills}
    shared/ai-hosts.json scripts/capture-web.mjs scripts/image-set.mjs web/image-set.cjs)

if(CMAKE_SCRIPT_MODE_FILE)
  # Never overwrite an unrelated directory, including in an in-source build.
  if(NOT IS_ABSOLUTE "${dest}" OR NOT EXISTS "${version_file}" OR IS_SYMLINK "${dest}"
     OR (EXISTS "${dest}" AND NOT EXISTS "${dest}/.edithere-build"))
    message(FATAL_ERROR "Not an EditHere build directory: ${dest}")
  endif()
  file(MAKE_DIRECTORY "${dest}")
  file(TOUCH "${dest}/.edithere-build")
  foreach(file IN LISTS cli_runtime_files)
    get_filename_component(directory "${file}" DIRECTORY)
    file(MAKE_DIRECTORY "${dest}/${directory}")
    file(COPY_FILE "${root}/${file}" "${dest}/${file}" ONLY_IF_DIFFERENT)
  endforeach()
  # Keep the GUI's post-link version.txt separate from this CLI-only build.
  file(COPY_FILE "${version_file}" "${dest}/version.txt" ONLY_IF_DIFFERENT)
  return()
endif()

add_custom_target(edithere_sync_cli_runtime
  COMMAND "${CMAKE_COMMAND}" "-Ddest=$<TARGET_FILE_DIR:edithere-cli>/edithere-runtime"
    "-Dversion_file=${CMAKE_CURRENT_BINARY_DIR}/version-configured.txt" -P "${CMAKE_CURRENT_LIST_FILE}"
  VERBATIM)
add_dependencies(edithere-cli edithere_sync_cli_runtime)
add_dependencies(EditHere edithere_sync_cli_runtime)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(file IN LISTS cli_runtime_files)
    get_filename_component(directory "${file}" DIRECTORY)
    install(FILES "${file}" DESTINATION "${CMAKE_INSTALL_DATADIR}/edithere/${directory}")
  endforeach()
endif()
