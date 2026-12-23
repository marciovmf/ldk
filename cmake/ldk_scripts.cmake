function(ldk_script_inputs output)
  set(files ${LDK_ENGINE_METADATA_INPUTS} "[game]" ${ARGN})
  list(JOIN files "\n" content)
  file(GENERATE OUTPUT "${output}" CONTENT "${content}\n")
endfunction()

# The CLI can also be run directly, outside a game build. Keep game
# declarations scoped to their runtree and explicit --inputs authoritative.
function(ldk_script_defaults)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>")
  ldk_script_inputs("${dir}/engine.txt")
  set(header "#define LDK_DEFAULT_ENGINE_INPUTS \"${dir}/engine.txt\"\n")
  string(APPEND header
    "static const struct { const char *root, *inputs; } s_defaults[] = {\n")
  get_property(games DIRECTORY PROPERTY LDK_SCRIPT_CATALOGS)
  foreach(game IN LISTS games)
    string(APPEND header "  ${game},\n")
  endforeach()
  if(EXISTS "${LDK_ROOT_DIR}/demo/demo.c")
    ldk_script_inputs("${dir}/demo.txt" "${LDK_ROOT_DIR}/demo/demo.c")
    string(APPEND header
      "  {\"${LDK_ROOT_DIR}/demo/runtree/\", \"${dir}/demo.txt\"},\n")
  endif()
  string(APPEND header "  {NULL, NULL}};\n")
  file(GENERATE OUTPUT "${dir}/ldk_script_defaults.h" CONTENT "${header}")
  target_include_directories(ldk_script_compiler PRIVATE "${dir}")
  target_compile_definitions(ldk_script_compiler PRIVATE LDK_SCRIPT_DEFAULT_CATALOG)
endfunction()

function(ldk_script_sources target root inputs)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/scripts/${target}/$<CONFIG>")
  set(index "")
  set(units "")
  set(manifest "${dir}/ldk_script_units.txt")
  set(sources)
  set(game_registry)
  if(OPTION_GAME_DIR AND root STREQUAL "${OPTION_GAME_DIR}/runtree")
    ldk_game_project_file_resolve(game_registry)
  endif()
  foreach(asset IN LISTS ARGN)
    set(import_args)
    set(import_registry)
    set(import_log "")
    if(game_registry)
      set(import_root "${root}")
      set(import_registry "${game_registry}")
    elseif(root STREQUAL "${LDK_ROOT_DIR}" AND asset MATCHES "^demo/runtree/")
      file(GLOB demo_registry LIST_DIRECTORIES false "${LDK_ROOT_DIR}/demo/*.ldk")
      list(LENGTH demo_registry demo_registry_count)
      if(demo_registry_count EQUAL 1)
        set(import_root "${LDK_ROOT_DIR}/demo/runtree")
        set(import_registry "${demo_registry}")
      endif()
    endif()
    if(import_registry)
      set(import_args --root "${import_root}" --registry "${import_registry}")
      set(import_log " --root \"${import_root}\" --registry \"${import_registry}\"")
    endif()
    string(SHA256 key "${asset}")
    string(SUBSTRING "${key}" 0 24 key)
    get_filename_component(label "${asset}" NAME)
    string(REGEX REPLACE "\\.script$" "" label "${label}")
    string(REGEX REPLACE "[^A-Za-z0-9_]" "_" label "${label}")
    # Keep the generated C symbol below the compiler's 63-character limit.
    string(SUBSTRING "${label}" 0 32 label)
    set(name "s_${label}_${key}")
    set(output "${dir}/${name}.c")
    set(header "${dir}/${name}.h")
    set(depfile "${output}.d")
    string(APPEND units "${name}\t${root}/${asset}\n")
    string(APPEND index "LDK_SCRIPT_UNIT(${name})\n")
    add_custom_command(OUTPUT "${output}" "${header}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${dir}"
      COMMAND ${CMAKE_COMMAND} -E echo
        "Compiling visual script: ${asset}"
      COMMAND ${CMAKE_COMMAND} -E echo
        "\"$<TARGET_FILE:ldk_script_compiler>\" --inputs \"${inputs}\" --emit-c \"${root}/${asset}\" \"${output}\" --asset \"${asset}\" --name \"${name}\"${import_log} --units \"${manifest}\" --depfile \"${depfile}\""
      COMMAND $<TARGET_FILE:ldk_script_compiler> --inputs "${inputs}"
        --emit-c "${root}/${asset}" "${output}" --asset "${asset}"
        --name "${name}" ${import_args} --units "${manifest}" --depfile "${depfile}"
      DEPFILE "${depfile}"
      DEPENDS ldk_script_compiler "${root}/${asset}" "${inputs}" "${manifest}" ${import_registry}
        ${LDK_ENGINE_METADATA_INPUTS} ${GAME_METADATA_INPUTS}
      COMMENT "Compiling ${asset} for ${target}"
      VERBATIM)
    list(APPEND sources "${output}" "${header}")
  endforeach()
  file(GENERATE OUTPUT "${dir}/ldk_script_units.inc" CONTENT "${index}")
  file(GENERATE OUTPUT "${manifest}" CONTENT "${units}")
  if(sources)
    # Headers from every script must exist before any C translation unit is
    # compiled, including on parallel builds and after deleting an output.
    add_custom_target(${target}_script_codegen DEPENDS ${sources})
    add_dependencies(${target} ${target}_script_codegen)
  endif()
  target_sources(${target} PRIVATE "${LDK_ROOT_DIR}/src/ldk_script_bundle.c"
    "${dir}/ldk_script_units.inc" ${sources})
  target_include_directories(${target} PRIVATE
    "${INCLUDE_DIR}" "${LDK_ROOT_DIR}/src" "${dir}")
  target_compile_features(${target} PRIVATE c_std_11)
  if(UNIX)
    target_link_libraries(${target} PRIVATE m)
  endif()
endfunction()

function(ldk_game_scripts game type output)
  set(root "${OPTION_GAME_DIR}/runtree")
  file(GLOB_RECURSE assets CONFIGURE_DEPENDS RELATIVE "${root}" "${root}/*.script")
  list(SORT assets)
  set(inputs "${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/${game}.txt")
  ldk_script_inputs("${inputs}" ${GAME_METADATA_INPUTS})
  set_property(DIRECTORY APPEND PROPERTY LDK_SCRIPT_CATALOGS
    "{\"${root}/\", \"${inputs}\"}")

  if(type STREQUAL "SHARED")
    # The editor copies this DLL at Play time. No game import library is needed.
    add_library(scripts SHARED)
    set_target_properties(scripts PROPERTIES PREFIX "" OUTPUT_NAME "scripts")
    target_compile_definitions(scripts PRIVATE LDK_SCRIPTS_DLL LDK_EDITOR)
    ldk_target_output_dirs(scripts RUNTIME "${output}" LIBRARY "${output}"
      ARCHIVE "${output}")
    add_dependencies(${game} scripts)
    set(target scripts)
  else()
    # The engine's explicit reference to ldk_scripts_get pulls the index and
    # every referenced script out of the game archive, even with dead stripping.
    target_compile_definitions(ldk_monolithic PRIVATE LDK_STATIC_SCRIPTS)
    set(target ${game})
  endif()
  ldk_script_sources(${target} "${root}" "${inputs}" ${assets})
endfunction()

function(ldk_script_bundle_test)
  set(GAME_METADATA_INPUTS "${LDK_ROOT_DIR}/demo/demo.c")
  set(inputs "${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/bundle_test.txt")
  ldk_script_inputs("${inputs}" ${GAME_METADATA_INPUTS})
  set(assets "src/tests/ldk_script_emission.script" "src/tests/ldk_script_scopes.script" "src/tests/ldk_script_legacy_character_move.script")
  foreach(script IN LISTS demo_scripts)
    file(RELATIVE_PATH asset "${LDK_ROOT_DIR}" "${script}")
    list(APPEND assets "${asset}")
  endforeach()
  add_executable(test_ldk_script_bundle src/tests/test_ldk_script_bundle.c)
  target_link_libraries(test_ldk_script_bundle PRIVATE ldk_script_model)
  target_compile_definitions(test_ldk_script_bundle PRIVATE LDK_STATIC_SCRIPTS)
  ldk_script_sources(test_ldk_script_bundle "${LDK_ROOT_DIR}" "${inputs}" ${assets})
  add_custom_target(test_script_bundle ALL
    COMMAND $<TARGET_FILE:test_ldk_script_bundle>
      "${LDK_ROOT_DIR}/demo/demo.c" ${LDK_ENGINE_METADATA_INPUTS}
    DEPENDS test_ldk_script_bundle
    WORKING_DIRECTORY "${LDK_ROOT_DIR}"
    VERBATIM)
endfunction()

# Runtime regression tests create graphs programmatically. Compile these using
# the same compiler and platform toolchain as game scripts, in an isolated
# build directory. No test-only graph executor is linked into the engine.
function(ldk_script_runtime_test target)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/script_fixture/$<CONFIG>")
  set(generator -G "${CMAKE_GENERATOR}")
  if(CMAKE_GENERATOR_PLATFORM)
    list(APPEND generator -A "${CMAKE_GENERATOR_PLATFORM}")
  endif()
  if(CMAKE_GENERATOR_TOOLSET)
    list(APPEND generator -T "${CMAKE_GENERATOR_TOOLSET}")
  endif()
  if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND generator "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}")
  elseif(NOT CMAKE_GENERATOR MATCHES "Visual Studio")
    list(APPEND generator "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}")
  endif()
  add_custom_target(ldk_script_fixture_configure
    COMMAND ${CMAKE_COMMAND} -S "${LDK_ROOT_DIR}/src/tests/script_fixture"
      -B "${dir}" ${generator} "-DCMAKE_BUILD_TYPE=$<CONFIG>"
      "-DLDK_ROOT=${LDK_ROOT_DIR}"
      "-DLDK_TEST_COMPILER=$<TARGET_FILE:ldk_script_compiler>"
      "-DLDK_TEST_INPUTS=${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/engine.txt"
    VERBATIM)
  add_dependencies(ldk_script_fixture_configure ldk_script_compiler)
  add_dependencies(${target} ldk_script_fixture_configure)
  file(GENERATE OUTPUT "${dir}/ldk_script_test_config.h" CONTENT
    "#define LDK_TEST_CMAKE \"${CMAKE_COMMAND}\"\n#define LDK_TEST_COMPILER \"$<TARGET_FILE:ldk_script_compiler>\"\n#define LDK_TEST_INPUTS \"${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/engine.txt\"\n#define LDK_TEST_DIR \"${dir}\"\n#define LDK_TEST_CONFIGURATION \"$<CONFIG>\"\n#define LDK_TEST_MODULE \"fixture${CMAKE_SHARED_LIBRARY_SUFFIX}\"\n")
  target_include_directories(${target} PRIVATE "${LDK_ROOT_DIR}/src" "${dir}")
endfunction()
