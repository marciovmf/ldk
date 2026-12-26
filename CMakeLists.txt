cmake_minimum_required(VERSION 4.3)

project("ldk")

# The editor passes the configuration from its project manifest independently
# of the CMake generator. Only single-config generators use CMAKE_BUILD_TYPE;
# multi-config generators select the actual configuration via --config.
get_property(_ldk_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (DEFINED OPTION_LDK_PROJECT_BUILD_CONFIG AND
    NOT "${OPTION_LDK_PROJECT_BUILD_CONFIG}" STREQUAL "")
  if (_ldk_multi_config)
    if (NOT "${OPTION_LDK_PROJECT_BUILD_CONFIG}" IN_LIST CMAKE_CONFIGURATION_TYPES)
      message(FATAL_ERROR
        "Requested LDK configuration '${OPTION_LDK_PROJECT_BUILD_CONFIG}' "
        "is unavailable in '${CMAKE_GENERATOR}'. "
        "Available configurations: ${CMAKE_CONFIGURATION_TYPES}")
    endif()
    message(STATUS "LDK project configuration: ${OPTION_LDK_PROJECT_BUILD_CONFIG} "
      "(multi-config generator: ${CMAKE_GENERATOR}; selected at build time via --config)")
  else()
    set(CMAKE_BUILD_TYPE "${OPTION_LDK_PROJECT_BUILD_CONFIG}"
      CACHE STRING "LDK build configuration" FORCE)
    message(STATUS "LDK project configuration: ${CMAKE_BUILD_TYPE} "
      "(single-config generator: ${CMAKE_GENERATOR})")
  endif()
elseif (NOT _ldk_multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "LDK build configuration" FORCE)
endif()

# --- MSVC RUNTIME -----------------------------------------------------------
# LDK DLL boundaries may pass CRT-owned objects between modules. Keep every
# configuration on the same dynamic release CRT (/MD), including Debug.
if (MSVC)
  if (DEFINED CMAKE_MSVC_RUNTIME_LIBRARY AND
      NOT "${CMAKE_MSVC_RUNTIME_LIBRARY}" STREQUAL "" AND
      NOT "${CMAKE_MSVC_RUNTIME_LIBRARY}" STREQUAL "MultiThreadedDLL")
    message(FATAL_ERROR
      "LDK requires the dynamic release CRT (/MD) for every configuration. "
      "CMAKE_MSVC_RUNTIME_LIBRARY is '${CMAKE_MSVC_RUNTIME_LIBRARY}'."
    )
  endif()

  foreach(_ldk_flags_var
      CMAKE_C_FLAGS
      CMAKE_C_FLAGS_DEBUG
      CMAKE_C_FLAGS_RELEASE
      CMAKE_C_FLAGS_RELWITHDEBINFO
      CMAKE_C_FLAGS_MINSIZEREL
      CMAKE_CXX_FLAGS
      CMAKE_CXX_FLAGS_DEBUG
      CMAKE_CXX_FLAGS_RELEASE
      CMAKE_CXX_FLAGS_RELWITHDEBINFO
      CMAKE_CXX_FLAGS_MINSIZEREL)
    if (DEFINED ${_ldk_flags_var})
      string(REPLACE ";" " " _ldk_flags "${${_ldk_flags_var}}")
      string(TOUPPER "${_ldk_flags}" _ldk_flags)
      if (_ldk_flags MATCHES "(^|[ \t])[-/](MTD|MT|MDD)([ \t]|$)")
        message(FATAL_ERROR
          "LDK requires /MD, but ${_ldk_flags_var} contains an incompatible "
          "MSVC runtime option: '${${_ldk_flags_var}}'."
        )
      endif()
    endif()
  endforeach()

  foreach(_ldk_env_var CL _CL_)
    if (DEFINED ENV{${_ldk_env_var}})
      string(TOUPPER "$ENV{${_ldk_env_var}}" _ldk_flags)
      if (_ldk_flags MATCHES "(^|[ \t])[-/](MTD|MT|MDD)([ \t]|$)")
        message(FATAL_ERROR
          "LDK requires /MD, but environment variable ${_ldk_env_var} "
          "contains an incompatible MSVC runtime option: "
          "'$ENV{${_ldk_env_var}}'."
        )
      endif()
    endif()
  endforeach()

  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL"
      CACHE STRING "MSVC runtime library used by LDK targets" FORCE)
endif()

option(OPTION_BUILD_SCRIPT_TOOLS_ONLY "Build the standalone script tool without LDK or OpenGL" OFF)
if (NOT OPTION_BUILD_SCRIPT_TOOLS_ONLY)
  find_package(OpenGL REQUIRED)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- GLOBAL OPTIONS ---------------------------------------------------------
option(OPTION_ADDRESS_SANITIZER           "Enable address sanitizer" OFF)
option(OPTION_BUILD_TESTS                 "Build and run tests" OFF)
option(OPTION_BUILD_EDITOR                "Build the editor executable" OFF)
option(OPTION_BUILD_GAME                  "Build the game as a DLL. Requires OPTION_GAME_DIR to be set." OFF)
option(OPTION_BUILD_GAME_LAUNCHER         "Build the game launcher executable. Requires OPTION_GAME_DIR to be set." OFF)
set(OPTION_GAME_DIR                    "" CACHE PATH "Game project root folder")
set(OPTION_GAME_PROJECT_FILE           "" CACHE FILEPATH "Optional explicit .ldk project file")
# A standalone game DLL uses the installed engine by default. Engine, editor,
# tests and launcher-only builds continue building their own engine sources.
set(_ldk_prebuilt_default OFF)
if (OPTION_BUILD_GAME AND NOT OPTION_BUILD_EDITOR AND
    NOT OPTION_BUILD_TESTS AND NOT OPTION_BUILD_GAME_LAUNCHER)
  set(_ldk_prebuilt_default ON)
endif()
option(OPTION_LDK_USE_PREBUILT "Link game DLL against a prebuilt LDK" ${_ldk_prebuilt_default})
set(OPTION_LDK_PREBUILT_DIR "" CACHE PATH "Root directory containing prebuilt LDK bin/ and lib/")
if (OPTION_LDK_USE_PREBUILT AND (OPTION_BUILD_EDITOR OR OPTION_BUILD_TESTS))
  message(FATAL_ERROR
    "OPTION_LDK_USE_PREBUILT is for game DLL builds only. "
    "Disable it when building the editor or engine tests.")
endif()

if (OPTION_ADDRESS_SANITIZER)
  add_compile_options(-fsanitize=address)
endif()

# --- GLOBAL OUTPUT DIRECTORIES ---------------------------------------------
set(LDK_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(LDK_OUTPUT_DIR "${LDK_ROOT_DIR}/bin/$<CONFIG>/")
# Keep engine binaries shared across game builds, but separate import libraries
# by configuration, compiler/ABI and target architecture.
string(TOLOWER "${CMAKE_C_COMPILER_ID}" LDK_COMPILER_ID)
if (CMAKE_C_COMPILER_ID STREQUAL "Clang" AND
    CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  set(LDK_COMPILER_ID "clang-cl")
endif()

# The generator target architecture takes precedence over the host architecture.
if (CMAKE_VS_PLATFORM_NAME)
  set(LDK_TARGET_ARCH "${CMAKE_VS_PLATFORM_NAME}")
elseif (CMAKE_GENERATOR_PLATFORM)
  set(LDK_TARGET_ARCH "${CMAKE_GENERATOR_PLATFORM}")
elseif (CMAKE_C_COMPILER_ARCHITECTURE_ID)
  set(LDK_TARGET_ARCH "${CMAKE_C_COMPILER_ARCHITECTURE_ID}")
else()
  set(LDK_TARGET_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
string(TOLOWER "${LDK_TARGET_ARCH}" LDK_TARGET_ARCH)
if (LDK_TARGET_ARCH MATCHES "^(amd64|x86_64|x64)$")
  set(LDK_TARGET_ARCH "x64")
elseif (LDK_TARGET_ARCH MATCHES "^(x86|win32|i[3-6]86)$")
  set(LDK_TARGET_ARCH "x86")
elseif (LDK_TARGET_ARCH MATCHES "^(arm64|aarch64)$")
  set(LDK_TARGET_ARCH "arm64")
endif()
# Some single-config generators report the host processor, even when the
# selected compiler target is 32-bit x86.
if (CMAKE_SIZEOF_VOID_P EQUAL 4 AND LDK_TARGET_ARCH STREQUAL "x64")
  set(LDK_TARGET_ARCH "x86")
endif()
string(REGEX REPLACE "[^a-z0-9_-]" "_" LDK_COMPILER_ID "${LDK_COMPILER_ID}")
string(REGEX REPLACE "[^a-z0-9_-]" "_" LDK_TARGET_ARCH "${LDK_TARGET_ARCH}")
set(LDK_COMPILER_PLATFORM "${LDK_COMPILER_ID}_${LDK_TARGET_ARCH}")
set(LDK_LIBRARY_DIR
  "${LDK_ROOT_DIR}/lib/$<CONFIG>/${LDK_COMPILER_PLATFORM}/")
set(LDK_IMPORT_LIBRARY_NAME
  "${CMAKE_IMPORT_LIBRARY_PREFIX}ldk${CMAKE_IMPORT_LIBRARY_SUFFIX}")
set(LDK_RUNTREE_DIR "${LDK_ROOT_DIR}/runtree")
set(INCLUDE_DIR "${LDK_ROOT_DIR}/include")

if (NOT OPTION_BUILD_SCRIPT_TOOLS_ONLY)
  include("${LDK_ROOT_DIR}/cmake/ldk_packages.cmake")
endif()

# --- PRINT OPTIONS ----------------------------------------------------------
add_custom_target(print_options ALL
  COMMAND ${CMAKE_COMMAND} -E echo ""
  COMMAND ${CMAKE_COMMAND} -E echo "CONFIG                           $<CONFIG>"
  COMMAND ${CMAKE_COMMAND} -E echo "LDK_OUTPUT_DIR                   ${LDK_OUTPUT_DIR}"
  COMMAND ${CMAKE_COMMAND} -E echo "LDK_LIBRARY_DIR                  ${LDK_LIBRARY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E echo "LDK_RUNTREE_DIR                  ${LDK_RUNTREE_DIR}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_ADDRESS_SANITIZER         ${OPTION_ADDRESS_SANITIZER}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_BUILD_EDITOR              ${OPTION_BUILD_EDITOR}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_BUILD_TESTS               ${OPTION_BUILD_TESTS}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_BUILD_GAME                ${OPTION_BUILD_GAME}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_BUILD_GAME_LAUNCHER       ${OPTION_BUILD_GAME_LAUNCHER}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_GAME_DIR                  ${OPTION_GAME_DIR}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_GAME_PROJECT_FILE         ${OPTION_GAME_PROJECT_FILE}"
  COMMAND ${CMAKE_COMMAND} -E echo "LDK_COMPILER_PLATFORM            ${LDK_COMPILER_PLATFORM}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_LDK_USE_PREBUILT          ${OPTION_LDK_USE_PREBUILT}"
  COMMAND ${CMAKE_COMMAND} -E echo "OPTION_LDK_PREBUILT_DIR          ${OPTION_LDK_PREBUILT_DIR}"
  COMMAND ${CMAKE_COMMAND} -E echo ""
)

# --- TARGET HELPERS ---------------------------------------------------------
function(ldk_target_defaults TARGET_NAME)

  if (MSVC)
    get_target_property(
      _ldk_target_runtime ${TARGET_NAME} MSVC_RUNTIME_LIBRARY)
    if (NOT "${_ldk_target_runtime}" STREQUAL "MultiThreadedDLL")
      message(FATAL_ERROR
        "Target '${TARGET_NAME}' must use /MD. Its MSVC_RUNTIME_LIBRARY is "
        "'${_ldk_target_runtime}'."
      )
    endif()

    get_target_property(
      _ldk_target_compile_options ${TARGET_NAME} COMPILE_OPTIONS)
    if (_ldk_target_compile_options)
      string(REPLACE ";" " "
        _ldk_target_compile_options "${_ldk_target_compile_options}")
      string(TOUPPER
        "${_ldk_target_compile_options}" _ldk_target_compile_options)
      if (_ldk_target_compile_options MATCHES
          "(^|[ \t])[-/](MTD|MT|MDD)([ \t]|$)")
        message(FATAL_ERROR
          "Target '${TARGET_NAME}' must use /MD, but its compile options "
          "contain an incompatible MSVC runtime option."
        )
      endif()
    endif()
  endif()

  add_dependencies(${TARGET_NAME} print_options)

  target_compile_definitions(${TARGET_NAME} PRIVATE
    $<$<CONFIG:Release>:${Release_DEFINITIONS}>
    $<$<CONFIG:RelWithDebInfo>:${RelWithDebInfo_DEFINITIONS}>
    $<$<CONFIG:Debug>:${Debug_DEFINITIONS}>
    $<$<CONFIG:MinSizeRel>:${MinSizeRel_DEFINITIONS}>
    LDK_BUILD_TYPE="$<CONFIG>"
  )

  target_compile_options(${TARGET_NAME} PRIVATE
    $<$<CONFIG:Release>:${Release_COMPILE_OPTIONS}>
    $<$<CONFIG:RelWithDebInfo>:${RelWithDebInfo_COMPILE_OPTIONS}>
    $<$<CONFIG:MinSizeRel>:${MinSizeRel_COMPILE_OPTIONS}>
    $<$<CONFIG:Debug>:${Debug_COMPILE_OPTIONS}>
  )

  target_link_libraries(${TARGET_NAME} PRIVATE
    $<$<CONFIG:Release>:${Release_LIBS}>
    $<$<CONFIG:RelWithDebInfo>:${RelWithDebInfo_LIBS}>
    $<$<CONFIG:MinSizeRel>:${MinSizeRel_LIBS}>
    $<$<CONFIG:Debug>:${Debug_LIBS}>
  )
endfunction()

function(ldk_target_output_dirs TARGET_NAME)
  set(options)
  set(oneValueArgs RUNTIME LIBRARY ARCHIVE)
  set(multiValueArgs)

  cmake_parse_arguments(
    OUT
    "${options}"
    "${oneValueArgs}"
    "${multiValueArgs}"
    ${ARGN}
  )

  if (OUT_RUNTIME)
    set_target_properties(${TARGET_NAME} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${OUT_RUNTIME}"
    )
  endif()

  if (OUT_LIBRARY)
    set_target_properties(${TARGET_NAME} PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${OUT_LIBRARY}"
    )
  endif()

  if (OUT_ARCHIVE)
    set_target_properties(${TARGET_NAME} PROPERTIES
      ARCHIVE_OUTPUT_DIRECTORY "${OUT_ARCHIVE}"
    )
  endif()
endfunction()

function(ldk_engine_target_defaults TARGET_NAME)
  ldk_target_defaults(${TARGET_NAME})

  target_compile_definitions(${TARGET_NAME} PRIVATE
    LDK_ENGINE
  )

  target_include_directories(${TARGET_NAME} PUBLIC
    ${INCLUDE_DIR}
  )

  target_link_libraries(${TARGET_NAME} PRIVATE
    ${LIBS}
    ${OPENGL_LIBRARY}
  )
endfunction()

set(HEADER_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated"
)

# ----------------------------------------------------------------------------
# Collect full path of all .h files in the folder specified by DIR.
# ----------------------------------------------------------------------------
function(ldk_collect_headers_from_dir OUT_VAR DIR)
  if(NOT IS_ABSOLUTE "${DIR}")
    get_filename_component(DIR "${CMAKE_CURRENT_SOURCE_DIR}/${DIR}" ABSOLUTE)
  endif()

  file(GLOB headers_in_dir CONFIGURE_DEPENDS
    LIST_DIRECTORIES false
    "${DIR}/*.h"
  )

  set(${OUT_VAR} "${headers_in_dir}" PARENT_SCOPE)
endfunction()


function(ldk_game_build)
  set(options)
  set(oneValueArgs TARGET TYPE ENGINE_TARGET OUTPUT_DIR)
  set(multiValueArgs
    SOURCES
    INCLUDE_DIRS
    DEFINITIONS
    LIBRARIES
    COMPONENT_DIRS
    SYSTEM_DIRS
  )

  cmake_parse_arguments(
    GAME
    "${options}"
    "${oneValueArgs}"
    "${multiValueArgs}"
    ${ARGN}
  )

  if (NOT GAME_TARGET)
    message(FATAL_ERROR "ldk_game_build requires TARGET")
  endif()

  if (NOT GAME_TYPE)
    message(FATAL_ERROR "ldk_game_build requires TYPE")
  endif()

  if (NOT GAME_ENGINE_TARGET)
    message(FATAL_ERROR "ldk_game_build requires ENGINE_TARGET")
  endif()

  if (NOT GAME_SOURCES)
    message(FATAL_ERROR "ldk_game_build requires SOURCES")
  endif()

  if (NOT TARGET ${GAME_ENGINE_TARGET})
    message(FATAL_ERROR "ldk_game_build: ENGINE_TARGET '${GAME_ENGINE_TARGET}' does not exist")
  endif()

  add_library(${GAME_TARGET} ${GAME_TYPE}
    ${GAME_SOURCES}
  )

  if ("${GAME_TYPE}" STREQUAL "SHARED")
    add_dependencies(${GAME_TARGET} comet) # make sure the tools are built
    if (OPTION_LDK_USE_PREBUILT)
      add_dependencies(${GAME_TARGET} ldk_prebuilt_check)
    endif()
  endif()

  ldk_target_defaults(${GAME_TARGET})
  if (GAME_OUTPUT_DIR)
    set(GAME_TARGET_OUTPUT_DIR "${GAME_OUTPUT_DIR}")
  else()
    set(GAME_TARGET_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/${GAME_TARGET}")
  endif()

  set(GAME_METADATA_DIR "${GAME_TARGET_OUTPUT_DIR}/generated")
  set(GAME_METADATA_HEADER "${GAME_METADATA_DIR}/generated_component_metadata.h")

  # ------------------------------------------------------------
  # Component and system metadata generation
  # ------------------------------------------------------------

  set(GAME_COMPONENT_HEADERS "")
  foreach(component_dir IN LISTS GAME_COMPONENT_DIRS)
    ldk_collect_headers_from_dir(headers_in_dir "${component_dir}")
    list(APPEND GAME_COMPONENT_HEADERS ${headers_in_dir})
  endforeach()
  list(REMOVE_DUPLICATES GAME_COMPONENT_HEADERS)

  set(GAME_SYSTEM_HEADERS "")
  foreach(system_dir IN LISTS GAME_SYSTEM_DIRS)
    ldk_collect_headers_from_dir(headers_in_dir "${system_dir}")
    list(APPEND GAME_SYSTEM_HEADERS ${headers_in_dir})
  endforeach()
  list(REMOVE_DUPLICATES GAME_SYSTEM_HEADERS)

  set(GAME_METADATA_INPUTS
    ${GAME_COMPONENT_HEADERS}
    ${GAME_SYSTEM_HEADERS}
  )

  # Function systems can be declared directly in game source files.
  # Feed existing C/C++ sources to Comet as metadata inputs as well.
  foreach(game_source IN LISTS GAME_SOURCES)
    if (IS_ABSOLUTE "${game_source}")
      set(game_source_abs "${game_source}")
    else()
      get_filename_component(game_source_abs "${game_source}" ABSOLUTE
        BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    if (EXISTS "${game_source_abs}")
      list(APPEND GAME_METADATA_INPUTS "${game_source_abs}")
    endif()
  endforeach()

  list(REMOVE_DUPLICATES GAME_METADATA_INPUTS)
  ldk_game_scripts("${GAME_TARGET}" "${GAME_TYPE}" "${GAME_TARGET_OUTPUT_DIR}")

  # Native systems are visible to the game's component annotations, but are
  # generated and registered separately by the engine.
  ldk_collect_headers_from_dir(GAME_NATIVE_SYSTEM_HEADERS "${INCLUDE_DIR}/system")
  ldk_collect_headers_from_dir(GAME_NATIVE_COMPONENT_HEADERS "${INCLUDE_DIR}/component")
  set(GAME_NATIVE_METADATA_INPUTS
    ${GAME_NATIVE_COMPONENT_HEADERS} ${GAME_NATIVE_SYSTEM_HEADERS}
    "${INCLUDE_DIR}/module/ldk_audio.h"
    "${INCLUDE_DIR}/module/ldk_ecs.h"
    "${INCLUDE_DIR}/module/ldk_asset_manager.h"
    "${INCLUDE_DIR}/ldk_mesh_geometry.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ldk_script_math.h")

  # Track the complete metadata input set, including .c/.cpp function-system
  # sources. When an input is removed, the remaining files can all be older
  # than the generated metadata header, so ordinary file dependencies alone
  # do not force Comet to run again. This generated input manifest changes
  # whenever the configured input set changes and makes removals invalidate
  # the generated metadata as well.
  set(GAME_METADATA_INPUTS_STAMP
    "${GAME_METADATA_DIR}/generated_component_metadata_inputs.txt")
  set(GAME_METADATA_INPUTS_TEXT "")
  foreach(metadata_input IN LISTS GAME_METADATA_INPUTS)
    file(TO_CMAKE_PATH "${metadata_input}" metadata_input_path)
    string(APPEND GAME_METADATA_INPUTS_TEXT "${metadata_input_path}\n")
  endforeach()
  foreach(metadata_input IN LISTS GAME_NATIVE_METADATA_INPUTS)
    file(TO_CMAKE_PATH "${metadata_input}" metadata_input_path)
    string(APPEND GAME_METADATA_INPUTS_TEXT "external:${metadata_input_path}\n")
  endforeach()
  # The input-set template changes when a component/system is added or removed.
  # Keeping templates outside generated/ lets the build restore deleted outputs.
  # The build rules below restore their working copies if generated/ is deleted.
  set(GAME_METADATA_TEMPLATE_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/metadata_templates/${GAME_TARGET}/$<CONFIG>")
  set(GAME_METADATA_INPUTS_TEMPLATE
    "${GAME_METADATA_TEMPLATE_DIR}/generated_component_metadata_inputs.txt")
  file(GENERATE OUTPUT "${GAME_METADATA_INPUTS_TEMPLATE}"
    CONTENT "${GAME_METADATA_INPUTS_TEXT}")

  # Include every header passed to Comet, including headers explicitly listed
  # in LDK_GAME_SOURCES. Never include .c/.cpp implementation files here.
  set(GAME_METADATA_INCLUDES_HEADER
    "${GAME_METADATA_DIR}/generated_component_metadata_includes.h")
  set(GAME_METADATA_INCLUDES_TEXT "")
  foreach(metadata_input IN LISTS GAME_METADATA_INPUTS)
    get_filename_component(metadata_extension "${metadata_input}" LAST_EXT)
    if (metadata_extension MATCHES "^[.](h|hpp|hh)$")
      file(TO_CMAKE_PATH "${metadata_input}" metadata_header)
      string(APPEND GAME_METADATA_INCLUDES_TEXT
        "#include \"${metadata_header}\"\n")
    endif()
  endforeach()

  # OUTPUT_DIR may contain $<CONFIG>; generate the companion in the same
  # configuration-specific directory as the Comet header.
  set(GAME_METADATA_INCLUDES_TEMPLATE
    "${GAME_METADATA_TEMPLATE_DIR}/generated_component_metadata_includes.h")
  file(GENERATE OUTPUT "${GAME_METADATA_INCLUDES_TEMPLATE}"
    CONTENT "${GAME_METADATA_INCLUDES_TEXT}")

  add_custom_command(
    OUTPUT "${GAME_METADATA_INPUTS_STAMP}" "${GAME_METADATA_INCLUDES_HEADER}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GAME_METADATA_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${GAME_METADATA_INPUTS_TEMPLATE}" "${GAME_METADATA_INPUTS_STAMP}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${GAME_METADATA_INCLUDES_TEMPLATE}" "${GAME_METADATA_INCLUDES_HEADER}"
    DEPENDS "${GAME_METADATA_INPUTS_TEMPLATE}" "${GAME_METADATA_INCLUDES_TEMPLATE}"
    VERBATIM
    COMMENT "Restoring game metadata companion files..."
  )

  add_custom_command(
    OUTPUT "${GAME_METADATA_HEADER}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GAME_METADATA_DIR}"
    COMMAND $<TARGET_FILE:comet>
      "${GAME_METADATA_HEADER}" ${GAME_METADATA_INPUTS}
      --external-systems ${GAME_NATIVE_METADATA_INPUTS}
    DEPENDS
      comet
      ${GAME_METADATA_INPUTS}
      ${GAME_NATIVE_METADATA_INPUTS}
      "${GAME_METADATA_INPUTS_STAMP}"
      "${GAME_METADATA_INCLUDES_HEADER}"
    COMMAND_EXPAND_LISTS
    VERBATIM
    COMMENT "Running component and system metadata extraction tool..."
  )

  add_custom_target(${GAME_TARGET}_metadata
    DEPENDS "${GAME_METADATA_HEADER}"
  )

  add_dependencies(${GAME_TARGET}
    ${GAME_TARGET}_metadata
  )

  # ------------------------------------------------------------
  # Normal game target setup
  # ------------------------------------------------------------

  target_include_directories(${GAME_TARGET} PRIVATE
    "${INCLUDE_DIR}"
    "${GAME_METADATA_DIR}"
    ${GAME_INCLUDE_DIRS}
  )

  target_compile_definitions(${GAME_TARGET} PRIVATE
    ${GAME_DEFINITIONS}
  )

  target_link_libraries(${GAME_TARGET} PRIVATE
    ${GAME_ENGINE_TARGET}
    ${GAME_LIBRARIES}
  )

  if ("${GAME_TYPE}" STREQUAL "SHARED")
    target_compile_definitions(${GAME_TARGET} PRIVATE
      LDK_SHAREDLIB
    )
  endif()

  if (GAME_OUTPUT_DIR)
    ldk_target_output_dirs(${GAME_TARGET}
      RUNTIME "${GAME_OUTPUT_DIR}"
      LIBRARY "${GAME_OUTPUT_DIR}"
      ARCHIVE "${GAME_OUTPUT_DIR}"
    )
  endif()
endfunction()



function(ldk_test_build)
  set(options "")
  set(oneValueArgs TARGET)
  set(multiValueArgs SOURCES LIBRARIES)
  cmake_parse_arguments(ARG "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

  if (NOT ARG_TARGET)
    message(FATAL_ERROR "TARGET parameter is required for ldk_test_build function.")
    return()
  endif()

  if (NOT ARG_SOURCES)
    message(FATAL_ERROR "SOURCES parameter is required for ldk_test_build function.")
    return()
  endif()

  if (NOT ARG_LIBRARIES)
    set(ARG_LIBRARIES ldk)
  else()
    list(APPEND ARG_LIBRARIES ldk)
  endif()

  add_executable(${ARG_TARGET} ${ARG_SOURCES})
  target_compile_definitions(${ARG_TARGET} PRIVATE LDK_SHAREDLIB)
  set_target_properties(${ARG_TARGET} PROPERTIES OUTPUT_NAME ${ARG_TARGET}${OUTPUT_NAME_SUFFIX})
  target_include_directories(${ARG_TARGET} PUBLIC ${INCLUDE_DIR})
  target_link_libraries(${ARG_TARGET} PRIVATE ${ARG_LIBRARIES})
  add_dependencies(${ARG_TARGET} ldk print_options)

  add_custom_target(test_${ARG_TARGET} ALL
    COMMAND $<TARGET_FILE:${ARG_TARGET}>
    COMMENT "Testing $<TARGET_FILE:${ARG_TARGET}>"
    DEPENDS ${ARG_TARGET} ldk
  )

  ldk_target_output_dirs(${ARG_TARGET}
    RUNTIME "${LDK_OUTPUT_DIR}"
    LIBRARY "${LDK_OUTPUT_DIR}"
    ARCHIVE "${LDK_OUTPUT_DIR}"
  )
endfunction()

# --- SOURCES ----------------------------------------------------------------
# Compile the same graph sources with the engine's ABI or the standalone ABI.
set(LDK_SCRIPT_MODEL_SOURCES
  ${INCLUDE_DIR}/ldk_script.h       src/ldk_script.c
  src/ldk_script_internal.h
  src/ldk_script_operators.h        src/ldk_script_operators.c
  src/ldk_script_io.c
  src/ldk_script_validate.c
  src/ldk_script_schema.h           src/ldk_script_schema.c
  src/ldk_value_serialization.h     src/ldk_value_serialization.c
  src/ldk_asset_path.c
)

set(LDK_COMET_SOURCES
  src/tool/comet/ldk_comet_common.c
  src/tool/comet/ldk_comet_inspect.c
  src/tool/comet/ldk_comet_enum.c
  src/tool/comet/ldk_comet_fields.c
  src/tool/comet/ldk_comet_component.c
  src/tool/comet/ldk_comet_system.c
  src/tool/comet/ldk_comet_callback.c
  src/tool/comet/ldk_comet_function.c
  src/tool/ldk_script_nodes.c
  src/tool/comet/ldk_comet_parse.c
  src/tool/comet/ldk_comet_emit.c
  src/tool/comet/ldk_comet_validate.c
  src/tool/comet/ldk_comet_generate.c
)

ldk_collect_headers_from_dir(
  LDK_ENGINE_COMPONENT_HEADERS "${INCLUDE_DIR}/component")
ldk_collect_headers_from_dir(
  LDK_ENGINE_SYSTEM_HEADERS "${INCLUDE_DIR}/system")

set(LDK_ENGINE_METADATA_INPUTS
  ${LDK_ENGINE_COMPONENT_HEADERS}
  ${LDK_ENGINE_SYSTEM_HEADERS}
  ${INCLUDE_DIR}/module/ldk_audio.h
  ${INCLUDE_DIR}/module/ldk_ecs.h
  ${INCLUDE_DIR}/module/ldk_scenegraph.h
  ${INCLUDE_DIR}/module/ldk_asset_manager.h
  ${INCLUDE_DIR}/ldk_mesh_asset.h
  ${INCLUDE_DIR}/ldk_material_asset.h
  ${INCLUDE_DIR}/ldk_skybox_asset.h
  ${INCLUDE_DIR}/ldk_script.h
  ${INCLUDE_DIR}/ldk_input_action.h
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ldk_script_math.h
  ${INCLUDE_DIR}/ldk_mesh_geometry.h
)

# The offline catalog supplies ldki_script_lookup. No game code is compiled.
add_library(ldk_script_model STATIC EXCLUDE_FROM_ALL
  ${LDK_SCRIPT_MODEL_SOURCES}
  src/ldk_script_prepare.c
  ${LDK_COMET_SOURCES}
  src/tool/script/ldk_script_stdx.c
  src/tool/script/ldk_script_catalog.h src/tool/script/ldk_script_catalog.c
)
target_include_directories(ldk_script_model PUBLIC "${INCLUDE_DIR}" "${LDK_ROOT_DIR}/src")
target_compile_definitions(ldk_script_model PUBLIC LDK_MONOLITHIC)
target_compile_features(ldk_script_model PUBLIC c_std_11)
if (UNIX)
  target_link_libraries(ldk_script_model PUBLIC m)
endif()

add_executable(ldk_script_compiler EXCLUDE_FROM_ALL
  src/tool/script/ldk_script_main.c
  src/tool/script/ldk_script_emit.h src/tool/script/ldk_script_emit.c
  src/tool/script/ldk_script_native_emit.h src/tool/script/ldk_script_native_emit.c
  src/ldk_script_compiled.h
)
target_link_libraries(ldk_script_compiler PRIVATE ldk_script_model)
ldk_target_output_dirs(ldk_script_compiler RUNTIME "${LDK_OUTPUT_DIR}")
if (OPTION_BUILD_SCRIPT_TOOLS_ONLY)
  set_target_properties(ldk_script_compiler PROPERTIES EXCLUDE_FROM_ALL FALSE)
endif()

include("${LDK_ROOT_DIR}/cmake/ldk_scripts.cmake")
cmake_language(DEFER CALL ldk_script_defaults)

# Explicit check for the repository's demo, independent of the selected game.
if (EXISTS "${LDK_ROOT_DIR}/demo/demo.c")
  file(GLOB demo_scripts CONFIGURE_DEPENDS
    "${LDK_ROOT_DIR}/demo/runtree/asset/script/*.script"
    "${LDK_ROOT_DIR}/demo/runtree/*.script")
  if (demo_scripts)
    set(demo_import_args)
    file(GLOB demo_registry CONFIGURE_DEPENDS LIST_DIRECTORIES false
      "${LDK_ROOT_DIR}/demo/*.ldk")
    list(LENGTH demo_registry demo_registry_count)
    if(demo_registry_count EQUAL 1)
      set(demo_import_args --root "${LDK_ROOT_DIR}/demo/runtree"
        --registry "${demo_registry}")
    endif()
    add_custom_target(ldk_check_demo_scripts
      COMMAND $<TARGET_FILE:ldk_script_compiler>
        --engine ${LDK_ENGINE_METADATA_INPUTS}
        --game "${LDK_ROOT_DIR}/demo/demo.c"
        ${demo_import_args} --check ${demo_scripts}
      DEPENDS ldk_script_compiler
      VERBATIM)
  endif()
endif()

if (OPTION_BUILD_TESTS)
  if(NOT OPTION_BUILD_SCRIPT_TOOLS_ONLY)
    ldk_script_bundle_test()
  endif()
  add_executable(test_ldk_script_model src/tests/test_ldk_script_model.c)
  target_link_libraries(test_ldk_script_model PRIVATE ldk_script_model)
  add_custom_target(test_script_model ALL
    COMMAND $<TARGET_FILE:test_ldk_script_model>
      "${LDK_ROOT_DIR}/src/tests/comet_fixture.h"
    DEPENDS test_ldk_script_model
    VERBATIM)

  set(script_fixture "${LDK_ROOT_DIR}/src/tests/ldk_script_emission.script")
  set(script_output "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>")
  set(script_generated "${script_output}/ldk_script_emission.c")
  add_custom_command(OUTPUT "${script_generated}" "${script_output}/ldk_script_emission.h"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${script_output}"
    COMMAND $<TARGET_FILE:ldk_script_compiler>
      --emit-c "${script_fixture}" "${script_generated}" --name fixture
    DEPENDS ldk_script_compiler "${script_fixture}"
    VERBATIM)
  # Link the generated translation unit without the model or engine.
  add_executable(test_ldk_script_emission
    src/tests/test_ldk_script_emission.c "${script_generated}"
    "${script_output}/ldk_script_emission.h")
  target_include_directories(test_ldk_script_emission PRIVATE
    "${INCLUDE_DIR}" "${LDK_ROOT_DIR}/src")
  target_compile_definitions(test_ldk_script_emission PRIVATE LDK_MONOLITHIC)
  target_compile_features(test_ldk_script_emission PRIVATE c_std_11)
  if (UNIX)
    target_link_libraries(test_ldk_script_emission PRIVATE m)
  endif()
  add_custom_target(test_script_emission ALL
    COMMAND $<TARGET_FILE:test_ldk_script_emission>
    DEPENDS test_ldk_script_emission
    VERBATIM)
  set(local_fixture "${LDK_ROOT_DIR}/src/tests/ldk_script_local_functions.script")
  set(local_generated "${script_output}/ldk_script_local_functions.c")
  add_custom_command(OUTPUT "${local_generated}" "${script_output}/ldk_script_local_functions.h"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${script_output}"
    COMMAND $<TARGET_FILE:ldk_script_compiler>
      --emit-c "${local_fixture}" "${local_generated}" --name local
    DEPENDS ldk_script_compiler "${local_fixture}"
    VERBATIM)
  add_executable(test_ldk_script_local_functions
    src/tests/test_ldk_script_local_functions.c "${local_generated}"
    "${script_output}/ldk_script_local_functions.h")
  target_include_directories(test_ldk_script_local_functions PRIVATE
    "${INCLUDE_DIR}" "${LDK_ROOT_DIR}/src")
  target_compile_definitions(test_ldk_script_local_functions PRIVATE LDK_MONOLITHIC)
  target_compile_features(test_ldk_script_local_functions PRIVATE c_std_11)
  if (UNIX)
    target_link_libraries(test_ldk_script_local_functions PRIVATE m)
  endif()
  add_custom_target(test_script_local_functions ALL
    COMMAND $<TARGET_FILE:test_ldk_script_local_functions>
    DEPENDS test_ldk_script_local_functions VERBATIM)
  set(import_fixture "${LDK_ROOT_DIR}/src/tests/script_imports")
  set(import_output "${script_output}/imports")
  set(import_manifest "${import_output}/units.txt")
  set(import_units "")
  set(import_generated)
  foreach(unit caller library facade)
    string(APPEND import_units "${unit}\t${import_fixture}/${unit}.script\n")
    set(source "${import_output}/${unit}.c")
    set(header "${import_output}/${unit}.h")
    add_custom_command(OUTPUT "${source}" "${header}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${import_output}"
      COMMAND $<TARGET_FILE:ldk_script_compiler>
        --emit-c "${import_fixture}/${unit}.script" "${source}"
        --root "${import_fixture}" --registry "${import_fixture}/test.ldk"
        --asset "${unit}.script" --name "${unit}"
        --units "${import_manifest}" --depfile "${source}.d"
      DEPFILE "${source}.d"
      DEPENDS ldk_script_compiler "${import_fixture}/${unit}.script"
        "${import_fixture}/test.ldk" "${import_manifest}"
      VERBATIM)
    list(APPEND import_generated "${source}" "${header}")
  endforeach()
  file(GENERATE OUTPUT "${import_manifest}" CONTENT "${import_units}")
  add_custom_target(test_ldk_script_imports_codegen DEPENDS ${import_generated})
  add_executable(test_ldk_script_imports
    src/tests/test_ldk_script_imports.c ${import_generated})
  add_dependencies(test_ldk_script_imports test_ldk_script_imports_codegen)
  target_include_directories(test_ldk_script_imports PRIVATE
    "${INCLUDE_DIR}" "${LDK_ROOT_DIR}/src" "${import_output}")
  target_compile_definitions(test_ldk_script_imports PRIVATE LDK_MONOLITHIC)
  target_compile_features(test_ldk_script_imports PRIVATE c_std_11)
  if (UNIX)
    target_link_libraries(test_ldk_script_imports PRIVATE m)
  endif()
  add_custom_target(test_script_imports ALL
    COMMAND $<TARGET_FILE:test_ldk_script_imports>
    COMMAND ${CMAKE_COMMAND}
      "-Dcompiler=$<TARGET_FILE:ldk_script_compiler>"
      "-Dinputs=${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/engine.txt"
      "-Dfixture=${import_fixture}"
      "-Doutput_dir=${import_output}/negative"
      -P "${LDK_ROOT_DIR}/cmake/ldk_script_import_test_failure.cmake"
    DEPENDS test_ldk_script_imports VERBATIM)
  add_custom_target(test_script_emission_failure ALL
    COMMAND ${CMAKE_COMMAND}
      "-Dcompiler=$<TARGET_FILE:ldk_script_compiler>"
      "-Dinputs=${CMAKE_CURRENT_BINARY_DIR}/script_inputs/$<CONFIG>/engine.txt"
      "-Dfixture=${LDK_ROOT_DIR}/src/tests/ldk_script_invalid_entry.script"
      "-Doutput_dir=${script_output}"
      -P "${LDK_ROOT_DIR}/cmake/ldk_script_test_failure.cmake"
    DEPENDS ldk_script_compiler
    VERBATIM)
endif()

if (OPTION_BUILD_SCRIPT_TOOLS_ONLY)
  return()
endif()

list(APPEND LDK_SOURCE
  # GL specific
  src/ldk_gl.h src/ldk_gl.c
  src/ldk_rhi_gl33.h src/ldk_rhi_gl33.c src/ldk_rhi_gl33_shaders.h

  # Core
  ${INCLUDE_DIR}/ldk.h              src/ldk.c
  ${INCLUDE_DIR}/ldk_input_action.h src/ldk_input_action.c
  ${INCLUDE_DIR}/ldk_property.h     src/ldk_property.c
  ${INCLUDE_DIR}/ldk_keyframe_animation.h src/ldk_keyframe_animation.c
  ${INCLUDE_DIR}/ldk_texture_atlas.h src/ldk_texture_atlas.c
  ${INCLUDE_DIR}/ldk_terrain.h src/ldk_terrain.c
  ${INCLUDE_DIR}/component/ldk_keyframe_animation_source.h
  src/component/ldk_keyframe_animation_source.c
  ${INCLUDE_DIR}/ldk_profiler.h     src/ldk_profiler.c
  ${INCLUDE_DIR}/ldk_os.h
  ${INCLUDE_DIR}/ldk_event.h
  ${INCLUDE_DIR}/ldk_asset.h
  ${INCLUDE_DIR}/ldk_color.h
  ${INCLUDE_DIR}/ldk_game.h
  src/ldk_engine_metadata.c
  ${INCLUDE_DIR}/ldk_common.h
  ${INCLUDE_DIR}/ldk_mesh.h
  ${INCLUDE_DIR}/ldk_mesh_asset.h   src/module/ldk_asset_mesh.c
  ${INCLUDE_DIR}/ldk_material.h    src/ldk_material.c
  ${INCLUDE_DIR}/ldk_material_io.h src/ldk_material_io.c
  ${INCLUDE_DIR}/ldk_material_asset.h src/module/ldk_asset_material.c
  ${INCLUDE_DIR}/ldk_skybox.h       src/ldk_skybox.c
  ${INCLUDE_DIR}/ldk_skybox_io.h    src/ldk_skybox_io.c
  ${INCLUDE_DIR}/ldk_skybox_asset.h src/module/ldk_asset_skybox.c
  ${INCLUDE_DIR}/ldk_resource.h
  ${INCLUDE_DIR}/ldk_geom.h         src/ldk_geom.c
  ${INCLUDE_DIR}/ldk_curve.h        src/ldk_curve.c
  ${INCLUDE_DIR}/ldk_mesh_geometry.h src/ldk_mesh_geometry.c
  ${INCLUDE_DIR}/ldk_creature_ik.h   src/ldk_creature_ik.c
  ${INCLUDE_DIR}/ldk_creature_chain.h src/ldk_creature_chain.c
  ${INCLUDE_DIR}/ldk_argparse.h     src/ldk_argparse.c
  ${INCLUDE_DIR}/ldk_ttf.h          src/ldk_ttf.c
  ${INCLUDE_DIR}/ldk_text.h         src/ldk_text.c
  ${INCLUDE_DIR}/ldk_image.h        src/ldk_image.c
  ${INCLUDE_DIR}/ldk_package.h      src/ldk_package.c
  ${INCLUDE_DIR}/ldk_project.h      src/ldk_project.c
  ${INCLUDE_DIR}/ldk_package.h      src/ldk_package.c
  ${INCLUDE_DIR}/ldk_scene.h        src/ldk_scene.c src/ldk_scene_internal.h
  ${LDK_SCRIPT_MODEL_SOURCES}
  src/ldk_script_runtime.h          src/ldk_script_runtime.c
  src/ldk_script_services.c
  src/ldk_script_functions.c
  src/ldk_script_callable.c
  ${INCLUDE_DIR}/ldk_function_arrays.h
  ${INCLUDE_DIR}/ldk_function.h     src/ldk_function.c
  ${INCLUDE_DIR}/ldk_type.h
  src/ldk_script_math.h
  ${INCLUDE_DIR}/ldk_scene_systems.h src/ldk_scene_systems.c
  ${INCLUDE_DIR}/ldk_raycast.h      src/ldk_raycast.c
  ${INCLUDE_DIR}/ldk_spatial_query.h src/ldk_spatial_query.c
  ${INCLUDE_DIR}/ldk_debug_draw.h   src/ldk_debug_draw.c
  # Modules
  ${INCLUDE_DIR}/module/ldk_audio.h           src/module/ldk_audio.c
  src/depend/miniaudio/miniaudio.h
  ${INCLUDE_DIR}/module/ldk_asset_manager.h   src/module/ldk_asset_manager.c
  src/module/ldk_asset_texture_atlas.c
  ${INCLUDE_DIR}/module/ldk_asset_source.h    src/module/ldk_asset_source.c
  ${INCLUDE_DIR}/module/ldk_component.h       src/module/ldk_component.c
  ${INCLUDE_DIR}/module/ldk_entity.h          src/module/ldk_entity.c
  ${INCLUDE_DIR}/module/ldk_jobs.h            src/module/ldk_jobs.c
  ${INCLUDE_DIR}/module/ldk_eventqueue.h      src/module/ldk_eventqueue.c
  ${INCLUDE_DIR}/module/ldk_ecs.h             src/module/ldk_ecs.c
  ${INCLUDE_DIR}/module/ldk_renderer.h        src/module/ldk_renderer.c
  src/module/ldk_renderer_mesh.c
  src/module/ldk_renderer_skybox.c
  src/module/ldk_renderer_texture.c
  src/module/ldk_renderer_material.c
  src/module/ldk_renderer_font.c
  src/module/ldk_renderer_private.h
  ${INCLUDE_DIR}/module/ldk_rhi.h             src/module/ldk_rhi.c
  ${INCLUDE_DIR}/module/ldk_system.h          src/module/ldk_system.c
  ${INCLUDE_DIR}/module/ldk_ui.h              src/module/ldk_ui.c src/module/ldk_ui_theme_io.c
  ${INCLUDE_DIR}/module/ldk_ui_graph.h
  src/module/ui/ldk_ui_graph.inl
  ${INCLUDE_DIR}/module/ldk_scenegraph.h      src/module/ldk_scenegraph.c
  ${INCLUDE_DIR}/module/ldk_scene_manager.h   src/module/ldk_scene_manager.c

  # Components
  ${INCLUDE_DIR}/component/ldk_transform.h    src/component/ldk_transform.c
  ${INCLUDE_DIR}/component/ldk_camera.h       src/component/ldk_camera.c
  ${INCLUDE_DIR}/component/ldk_light.h        src/component/ldk_light.c
  ${INCLUDE_DIR}/component/ldk_mesh_source.h  src/component/ldk_mesh_source.c
  ${INCLUDE_DIR}/component/ldk_line.h         src/component/ldk_line.c
  ${INCLUDE_DIR}/component/ldk_trail.h        src/component/ldk_trail.c
  ${INCLUDE_DIR}/component/ldk_material_instance.h src/component/ldk_material_instance.c
  ${INCLUDE_DIR}/component/ldk_text3d.h       src/component/ldk_text3d.c
  ${INCLUDE_DIR}/component/ldk_instanced_mesh_source.h
  src/component/ldk_instanced_mesh_source.c
  ${INCLUDE_DIR}/component/ldk_particle_emitter.h
  src/component/ldk_particle_emitter.c
  ${INCLUDE_DIR}/component/ldk_post_processing.h
  src/component/ldk_post_processing.c
  ${INCLUDE_DIR}/component/ldk_audio_source.h
  src/component/ldk_audio_source.c
  ${INCLUDE_DIR}/component/ldk_grass_interact.h
  src/component/ldk_grass_interact.c
  ${INCLUDE_DIR}/component/ldk_occlusion_reveal.h
  src/component/ldk_occlusion_reveal.c
  ${INCLUDE_DIR}/component/ldk_creature.h
  src/component/ldk_creature.c
  ${INCLUDE_DIR}/system/ldk_creature_system.h
  src/system/ldk_creature_system.c
  ${INCLUDE_DIR}/component/ldk_terrain_follower.h
  src/component/ldk_terrain_follower.c
  ${INCLUDE_DIR}/component/ldk_spring_arm.h src/component/ldk_spring_arm.c
  ${INCLUDE_DIR}/component/ldk_collider.h src/component/ldk_collider.c
  ${INCLUDE_DIR}/component/ldk_character_movement.h
  src/component/ldk_character_movement.c
  ${INCLUDE_DIR}/component/ldk_character_controller.h
  src/component/ldk_character_controller.c
  ${INCLUDE_DIR}/component/ldk_terrain_component.h
  src/component/ldk_terrain_component.c

  # Systems
  ${INCLUDE_DIR}/system/ldk_terrain_follower_system.h
  src/system/ldk_terrain_follower_system.c
  ${INCLUDE_DIR}/system/ldk_spring_arm_system.h src/system/ldk_spring_arm_system.c
  ${INCLUDE_DIR}/system/ldk_character_movement_system.h
  src/system/ldk_character_movement_system.c
  ${INCLUDE_DIR}/system/ldk_character_controller_system.h
  src/system/ldk_character_controller_system.c
  ${INCLUDE_DIR}/system/ldk_grass_system.h
  src/system/ldk_grass_system.c
  ${INCLUDE_DIR}/system/ldk_terrain_system.h
  src/system/ldk_terrain_system.c
  ${INCLUDE_DIR}/system/ldk_water_system.h
  src/system/ldk_water_system.c
  ${INCLUDE_DIR}/system/ldk_particle_system.h
  src/system/ldk_particle_system.c
)

if (WIN32)
  set(LDK_WINDOWS_DPI_MANIFEST
    "${LDK_ROOT_DIR}/src/ldk_windows_dpi.manifest"
  )

  function(ldk_target_dpi_aware TARGET_NAME)
    if (MSVC)
      # Let CMake's vs_link_exe wrapper merge and embed the manifest once.
      target_sources(${TARGET_NAME} PRIVATE
        "${LDK_WINDOWS_DPI_MANIFEST}"
      )
    else()
      # Resource-script fallback for other Windows toolchains.
      configure_file(
        "${LDK_ROOT_DIR}/src/ldk_windows_resources.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/ldk_windows_resources.rc"
        @ONLY
      )
      target_sources(${TARGET_NAME} PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/ldk_windows_resources.rc"
      )
    endif()
  endfunction()

  list(APPEND LDK_SOURCE
    src/ldk_os_win32.c
  )
  set(LIBS dbghelp.lib comdlg32.lib)

  list(APPEND Release_LIBS ${LIBS})
  list(APPEND Release_DEFINITIONS)
  list(APPEND Release_COMPILE_OPTIONS /O2)

  list(APPEND RelWithDebInfo_LIBS ${LIBS})
  list(APPEND RelWithDebInfo_DEFINITIONS ${Release_DEFINITIONS} LDK_DEBUG)
  list(APPEND RelWithDebInfo_COMPILE_OPTIONS ${Release_COMPILE_OPTIONS})

  list(APPEND MinSizeRel_LIBS ${LIBS})
  list(APPEND MinSizeRel_DEFINITIONS ${Release_DEFINITIONS} LDK_DEBUG)
  list(APPEND MinSizeRel_COMPILE_OPTIONS ${Release_COMPILE_OPTIONS})

  list(APPEND Debug_LIBS ${LIBS})
  list(APPEND Debug_DEFINITIONS LDK_DEBUG)
  list(APPEND Debug_COMPILE_OPTIONS /Zi /DEBUG)
else()
  message(FATAL_ERROR "UNSUPPORTED PLATFORM")
endif()

# --- ENGINE SHARED / PREBUILT -------------------------------------------------
if (OPTION_LDK_USE_PREBUILT)
  if (NOT OPTION_LDK_PREBUILT_DIR)
    set(OPTION_LDK_PREBUILT_DIR "${LDK_ROOT_DIR}")
  endif()
  get_filename_component(LDK_PREBUILT_ROOT "${OPTION_LDK_PREBUILT_DIR}" ABSOLUTE)
  if (NOT IS_DIRECTORY "${LDK_PREBUILT_ROOT}/include")
    message(FATAL_ERROR
      "Prebuilt LDK include directory not found: ${LDK_PREBUILT_ROOT}/include")
  endif()

  add_library(ldk SHARED IMPORTED GLOBAL)
  set_target_properties(ldk PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${LDK_PREBUILT_ROOT}/include"
    IMPORTED_CONFIGURATIONS "Debug;Release;RelWithDebInfo;MinSizeRel"
  )
  foreach(_ldk_cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${_ldk_cfg}" _ldk_cfg_upper)
    set_target_properties(ldk PROPERTIES
      "IMPORTED_IMPLIB_${_ldk_cfg_upper}"
        "${LDK_PREBUILT_ROOT}/lib/${_ldk_cfg}/${LDK_COMPILER_PLATFORM}/${LDK_IMPORT_LIBRARY_NAME}"
      "IMPORTED_LOCATION_${_ldk_cfg_upper}"
        "${LDK_PREBUILT_ROOT}/bin/${_ldk_cfg}/ldk.dll"
    )
  endforeach()

  # Run on *every* game build, not only on CMake reconfiguration. It checks
  # the selected configuration, reports missing artifacts and warns when
  # engine sources have become newer than the published engine DLL.
  add_custom_target(ldk_prebuilt_check
    COMMAND "${CMAKE_COMMAND}"
      "-DLDK_PREBUILT_ROOT=${LDK_PREBUILT_ROOT}"
      "-DLDK_ENGINE_SOURCE_ROOT=${LDK_ROOT_DIR}"
      "-DLDK_PREBUILT_CONFIG=$<CONFIG>"
      "-DLDK_PREBUILT_PLATFORM=${LDK_COMPILER_PLATFORM}"
      "-DLDK_PREBUILT_ARCH=${LDK_TARGET_ARCH}"
      "-DLDK_PREBUILT_IMPORT_NAME=${LDK_IMPORT_LIBRARY_NAME}"
      -P "${LDK_ROOT_DIR}/cmake/ldk_prebuilt_check.cmake"
    VERBATIM
    COMMENT "Checking prebuilt LDK for $<CONFIG> (${LDK_COMPILER_PLATFORM})"
  )
else()
  add_library(ldk SHARED ${LDK_SOURCE})
  ldk_engine_target_defaults(ldk)

  target_compile_definitions(ldk PRIVATE
    LDK_SHAREDLIB
    LDK_EDITOR
  )

  ldk_target_output_dirs(ldk
    RUNTIME "${LDK_OUTPUT_DIR}"
    LIBRARY "${LDK_OUTPUT_DIR}"
    ARCHIVE "${LDK_LIBRARY_DIR}"
  )

  add_dependencies(ldk print_options ldk_script_compiler)
endif()

# --- BOX TOOL -----------------------------------------------------------------

add_executable(ldk_box
  src/tool/box/ldk_box.c
  src/ldk_package.c
  src/ldk_asset_path.c
)
ldk_target_defaults(ldk_box)
target_include_directories(ldk_box PRIVATE ${INCLUDE_DIR})
set_target_properties(ldk_box PROPERTIES OUTPUT_NAME box)
ldk_target_output_dirs(ldk_box
  RUNTIME "${LDK_OUTPUT_DIR}"
  LIBRARY "${LDK_OUTPUT_DIR}"
  ARCHIVE "${LDK_LIBRARY_DIR}"
)

# --- COMET TOOL ---------------------------------------------------------------

# component meta generator tool
add_executable(comet
  src/tool/comet/ldk_comet_main.c
  ${LDK_COMET_SOURCES}
)
ldk_target_defaults(comet)
target_include_directories(comet PRIVATE ${INCLUDE_DIR})
ldk_target_output_dirs(comet
  RUNTIME "${LDK_OUTPUT_DIR}"
  LIBRARY "${LDK_OUTPUT_DIR}"
  ARCHIVE "${LDK_LIBRARY_DIR}"
)

if (NOT OPTION_LDK_USE_PREBUILT OR OPTION_BUILD_GAME_LAUNCHER)
  set(LDK_ENGINE_METADATA_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated/ldk_engine")
  set(LDK_ENGINE_METADATA_HEADER
    "${LDK_ENGINE_METADATA_DIR}/generated_engine_component_metadata.h")
  set(LDK_ENGINE_METADATA_INCLUDES_HEADER
    "${LDK_ENGINE_METADATA_DIR}/generated_engine_component_metadata_includes.h")

  set(LDK_ENGINE_METADATA_INPUTS_STAMP
    "${LDK_ENGINE_METADATA_DIR}/generated_engine_component_metadata_inputs.txt")
  set(LDK_ENGINE_METADATA_INPUTS_TEXT "")
  foreach(metadata_input IN LISTS LDK_ENGINE_METADATA_INPUTS)
    file(TO_CMAKE_PATH "${metadata_input}" metadata_input_path)
    string(APPEND LDK_ENGINE_METADATA_INPUTS_TEXT "${metadata_input_path}\n")
  endforeach()
  # Store metadata templates outside generated/ so deleted outputs can be rebuilt.
  set(LDK_ENGINE_METADATA_TEMPLATE_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/metadata_templates/ldk_engine/$<CONFIG>")
  set(LDK_ENGINE_METADATA_INPUTS_TEMPLATE
    "${LDK_ENGINE_METADATA_TEMPLATE_DIR}/generated_engine_component_metadata_inputs.txt")
  file(GENERATE OUTPUT "${LDK_ENGINE_METADATA_INPUTS_TEMPLATE}"
    CONTENT "${LDK_ENGINE_METADATA_INPUTS_TEXT}")

  set(LDK_ENGINE_METADATA_INCLUDES_TEXT "")
  foreach(metadata_input IN LISTS LDK_ENGINE_METADATA_INPUTS)
    file(TO_CMAKE_PATH "${metadata_input}" metadata_header)
    string(APPEND LDK_ENGINE_METADATA_INCLUDES_TEXT
      "#include \"${metadata_header}\"\n")
  endforeach()

  set(LDK_ENGINE_METADATA_INCLUDES_TEMPLATE
    "${LDK_ENGINE_METADATA_TEMPLATE_DIR}/generated_engine_component_metadata_includes.h")
  file(GENERATE OUTPUT "${LDK_ENGINE_METADATA_INCLUDES_TEMPLATE}"
    CONTENT "${LDK_ENGINE_METADATA_INCLUDES_TEXT}")

  add_custom_command(
    OUTPUT "${LDK_ENGINE_METADATA_INPUTS_STAMP}" "${LDK_ENGINE_METADATA_INCLUDES_HEADER}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${LDK_ENGINE_METADATA_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${LDK_ENGINE_METADATA_INPUTS_TEMPLATE}" "${LDK_ENGINE_METADATA_INPUTS_STAMP}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${LDK_ENGINE_METADATA_INCLUDES_TEMPLATE}" "${LDK_ENGINE_METADATA_INCLUDES_HEADER}"
    DEPENDS "${LDK_ENGINE_METADATA_INPUTS_TEMPLATE}" "${LDK_ENGINE_METADATA_INCLUDES_TEMPLATE}"
    VERBATIM
    COMMENT "Restoring engine metadata companion files..."
  )

  add_custom_command(
    OUTPUT "${LDK_ENGINE_METADATA_HEADER}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${LDK_ENGINE_METADATA_DIR}"
    COMMAND $<TARGET_FILE:comet>
      "${LDK_ENGINE_METADATA_HEADER}" ${LDK_ENGINE_METADATA_INPUTS}
    DEPENDS
      comet
      ${LDK_ENGINE_METADATA_INPUTS}
      "${LDK_ENGINE_METADATA_INPUTS_STAMP}"
      "${LDK_ENGINE_METADATA_INCLUDES_HEADER}"
    COMMAND_EXPAND_LISTS
    VERBATIM
    COMMENT "Running engine component and system metadata extraction tool..."
  )

  add_custom_target(ldk_engine_metadata
    DEPENDS "${LDK_ENGINE_METADATA_HEADER}"
  )

  add_dependencies(ldk ldk_engine_metadata)
  target_include_directories(ldk PRIVATE "${LDK_ENGINE_METADATA_DIR}")

endif()

# --- EDITOR -----------------------------------------------------------------
if (OPTION_BUILD_EDITOR)
  set(LDK_EDITOR_BUILD_INFO_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated/ldk_editor")
  set(LDK_EDITOR_BUILD_INFO_HEADER
    "${LDK_EDITOR_BUILD_INFO_DIR}/ldk_editor_build_info.h")

  # Refresh on every editor build; the script only writes changed contents.
  add_custom_target(ldk_editor_build_info
    COMMAND "${CMAKE_COMMAND}"
      "-DLDK_SOURCE_DIR=${LDK_ROOT_DIR}"
      "-DLDK_BUILD_INFO_HEADER=${LDK_EDITOR_BUILD_INFO_HEADER}"
      -P "${LDK_ROOT_DIR}/cmake/ldk_editor_build_info.cmake"
    BYPRODUCTS "${LDK_EDITOR_BUILD_INFO_HEADER}"
    VERBATIM
  )

  add_executable(ldk_editor
    src/editor/ldk_app_editor.c
    src/editor/ldk_editor_build.h
    src/editor/ldk_editor_build.c
    src/editor/ldk_editor_entity_ops.h
    src/editor/ldk_editor_entity_ops.c
    src/editor/ldk_editor_font.h
    src/editor/ldk_editor_font.c
    src/editor/ldk_editor_game_module.h
    src/editor/ldk_editor_game_module.c
    src/editor/ldk_editor_game_viewer.h
    src/editor/ldk_editor_game_viewer.c
    src/editor/ldk_editor_input.h
    src/editor/ldk_editor_input.c
    src/editor/ldk_editor_play.h
    src/editor/ldk_editor_play.c
    src/editor/project/ldk_editor_project.h
    src/editor/project/ldk_editor_project.c
    src/editor/ldk_editor_asset_registry.h
    src/editor/ldk_editor_asset_registry.c
    include/editor/ldk_editor.h
    src/editor/ldk_editor_ui.c
    src/editor/ldk_editor_menubar.h
    src/editor/ldk_editor_menubar.c
    src/editor/ldk_editor_statusbar.h
    src/editor/ldk_editor_statusbar.c
    src/editor/ldk_editor_toolbar.h
    src/editor/ldk_editor_toolbar.c
    src/editor/scene/ldk_editor_scene_viewer.h
    src/editor/scene/ldk_editor_scene_viewer.c
    src/editor/undo/ldk_editor_undo.h
    src/editor/undo/ldk_editor_undo.c
    src/editor/ldk_editor_settings.h
    src/editor/ldk_editor_settings.c
    src/editor/project/ldk_editor_project_options.h
    src/editor/project/ldk_editor_project_options.c
    src/editor/project/ldk_editor_project_window.h
    src/editor/project/ldk_editor_project_window.c
    src/editor/project/ldk_editor_project_create.h
    src/editor/project/ldk_editor_project_create.c
    src/editor/scene/ldk_editor_scene_ops.h
    src/editor/scene/ldk_editor_scene_ops.c
    src/editor/scene/ldk_editor_scene_apply.h
    src/editor/scene/ldk_editor_scene_apply.c
    src/editor/scene/ldk_editor_scene_catalog.h
    src/editor/scene/ldk_editor_scene_catalog.c
    src/editor/ldk_editor_name_catalog.h
    src/editor/ldk_editor_name_catalog.c
    src/editor/ldk_editor_tag_catalog.h
    src/editor/ldk_editor_tag_catalog.c
    src/editor/ldk_editor_layer_catalog.h
    src/editor/ldk_editor_layer_catalog.c
    src/editor/ldk_editor_package_catalog.h
    src/editor/ldk_editor_package_catalog.c
    src/editor/ldk_editor_theme.h
    src/editor/ldk_editor_theme.c
    src/editor/dock/ldk_editor_dock.h
    src/editor/dock/ldk_editor_dock.c
    src/editor/dock/ldk_editor_dock_private.h
    src/editor/dock/ldk_editor_dock_layout.c
    src/editor/dock/ldk_editor_dock_windows.c
    src/editor/ldk_editor_animation.h
    src/editor/ldk_editor_animation.c
    src/editor/schematics/ldk_editor_schematics.h
    src/editor/schematics/ldk_editor_schematics.c
    src/editor/ldk_editor_value.h
    src/editor/ldk_editor_value.c
    src/editor/ldk_editor_texture_atlas.h
    src/editor/ldk_editor_texture_atlas.c
    src/editor/ldk_editor_terrain.h
    src/editor/ldk_editor_terrain.c
    src/editor/ldk_editor_camera.h
    src/editor/ldk_editor_camera.c
    src/editor/ldk_editor_grid.h
    src/editor/ldk_editor_grid.c
    src/editor/ldk_editor_gizmo.h
    src/editor/ldk_editor_gizmo.c
    src/editor/ldk_editor_collider_gizmo.h
    src/editor/ldk_editor_collider_gizmo.c
    src/editor/ldk_editor_console.h
    src/editor/ldk_editor_console.c
    src/editor/ldk_editor_color_picker.h
    src/editor/ldk_editor_color_picker.c
    src/editor/inspector/ldk_editor_inspector.h
    src/editor/inspector/ldk_editor_inspector.c
    src/editor/inspector/ldk_editor_inspector_private.h
    src/editor/inspector/ldk_editor_inspector_property.c
    src/editor/inspector/ldk_editor_inspector_asset.c
    src/editor/inspector/ldk_editor_inspector_material.c
    src/editor/inspector/ldk_editor_inspector_mesh_instances.c
    src/editor/undo/ldk_editor_undo_property.h
    src/editor/undo/ldk_editor_undo_property.c
    src/editor/ldk_editor_asset_field.h
    src/editor/ldk_editor_asset_field.c
    src/editor/ldk_editor_callbacks.c
    src/editor/file_explorer/ldk_editor_file_explorer.h
    src/editor/file_explorer/ldk_editor_file_explorer.c
    src/editor/file_explorer/ldk_editor_file_explorer_private.h
    src/editor/file_explorer/ldk_editor_file_explorer_thumbnail.c
    src/editor/file_explorer/ldk_editor_file_explorer_directory_cache.c
    src/editor/file_explorer/ldk_editor_file_explorer_file_ops.c
    src/editor/ldk_editor_hierarchy_viewer.h
    src/editor/ldk_editor_hierarchy_viewer.c
    src/editor/ldk_editor_profiler.h
    src/editor/ldk_editor_profiler.c
    src/editor/ldk_editor_cmd.h
    src/editor/ldk_editor_cmd.c
    src/editor/ldk_ui_drag_n_drop.h
    src/editor/ldk_ui_drag_n_drop.c
  )
  # ldk_editor exports its ABI/configuration getters. On Windows this
  # executable has its own import library; never overwrite the engine's ldk.lib.
  set_target_properties(ldk_editor PROPERTIES
    OUTPUT_NAME "ldk"
    ENABLE_EXPORTS ON
    ARCHIVE_OUTPUT_NAME "ldk_editor"
    PDB_NAME "ldk_editor"
  )
  add_dependencies(ldk_editor comet ldk_box) # make sure the tools are built
  add_dependencies(ldk_editor ldk_editor_build_info)
  ldk_target_defaults(ldk_editor)
  ldk_target_dpi_aware(ldk_editor)

  target_include_directories(ldk_editor PRIVATE
    ${INCLUDE_DIR}
    "${LDK_EDITOR_BUILD_INFO_DIR}"
  )

  target_compile_definitions(ldk_editor PRIVATE
    LDK_SHAREDLIB
    LDK_EDITOR
  )

  target_link_libraries(ldk_editor PRIVATE ldk)

  ldk_target_output_dirs(ldk_editor
    RUNTIME "${LDK_OUTPUT_DIR}"
    LIBRARY "${LDK_OUTPUT_DIR}"
    ARCHIVE "${LDK_LIBRARY_DIR}"
  )
endif()

# --- GAME CONFIG ------------------------------------------------------------
if (OPTION_BUILD_GAME OR OPTION_BUILD_GAME_LAUNCHER)
  if (NOT OPTION_GAME_DIR)
    message(FATAL_ERROR "Game build requires OPTION_GAME_DIR to be set.")
  endif()

  set(LDK_GAME_CMAKE "${OPTION_GAME_DIR}/ldk_game.cmake")

  if (NOT EXISTS "${LDK_GAME_CMAKE}")
    message(FATAL_ERROR "Game config not found: ${LDK_GAME_CMAKE}")
  endif()

  include("${LDK_GAME_CMAKE}")
endif()

# --- GAME MODULE ------------------------------------------------------------
if (OPTION_BUILD_GAME)

  # Editor-initiated builds pass the ABI compiled into the running engine,
  # not a value read from the headers on disk. Catch an out-of-date engine
  # before compiling a DLL that the editor will reject.
  if (OPTION_LDK_USE_PREBUILT AND DEFINED OPTION_LDK_EXPECTED_GAME_ABI)
    set(_ldk_game_abi_header "${LDK_ROOT_DIR}/include/ldk_game.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${_ldk_game_abi_header}")
    file(STRINGS "${_ldk_game_abi_header}" _ldk_game_abi_define
      REGEX "^#[ 	]*define[ 	]+LDK_GAME_ABI_VERSION[ 	]+[0-9]+[uU]?([ 	]|$)")
    string(REGEX MATCH
      "^#[ 	]*define[ 	]+LDK_GAME_ABI_VERSION[ 	]+([0-9]+)[uU]?([ 	]|$)"
      _ldk_game_abi_match "${_ldk_game_abi_define}")
    set(_ldk_game_abi "${CMAKE_MATCH_1}")
    if ("${_ldk_game_abi_match}" STREQUAL "")
      message(FATAL_ERROR
        "Could not read LDK_GAME_ABI_VERSION from '${_ldk_game_abi_header}'.")
    endif()
    if (NOT "${_ldk_game_abi}" STREQUAL "${OPTION_LDK_EXPECTED_GAME_ABI}")
      message(FATAL_ERROR
        "Incompatible game DLL ABI: the running engine expects ABI "
        "${OPTION_LDK_EXPECTED_GAME_ABI}, but the game headers declare ABI "
        "${_ldk_game_abi}.\n"
        "Header: ${_ldk_game_abi_header}\n"
        "Rebuild engine and editor from the same LDK source tree, restart "
        "the editor, then configure and build the game again.")
    endif()
    message(STATUS "Game ABI validated against running engine: ${_ldk_game_abi}")
    list(APPEND LDK_GAME_DEFINITIONS
      "LDK_EXPECTED_GAME_ABI_VERSION=${OPTION_LDK_EXPECTED_GAME_ABI}")
  endif()

  # Includes game metadata source
  list(APPEND LDK_GAME_SOURCES )

  ldk_game_build(
    TARGET game
    TYPE SHARED
    ENGINE_TARGET ldk
    SOURCES ${LDK_GAME_SOURCES} ${LDK_GAME_EDITOR_SOURCES} "src/ldk_game_metadata.c"
    INCLUDE_DIRS ${LDK_GAME_INCLUDE_DIRS}
    COMPONENT_DIRS ${LDK_GAME_COMPONENT_DIRS}
    SYSTEM_DIRS ${LDK_GAME_SYSTEM_DIRS}
    DEFINITIONS
    ${LDK_GAME_DEFINITIONS}
    LDK_GAME_DLL
    LDK_EDITOR
    LIBRARIES ${LDK_GAME_LIBRARIES}
    OUTPUT_DIR "${OPTION_GAME_DIR}/.ldk/$<CONFIG>"
  )
endif()

# --- GAME LAUNCHER ----------------------------------------------------------
if (OPTION_BUILD_GAME_LAUNCHER)
  add_library(ldk_monolithic STATIC ${LDK_SOURCE})
  add_dependencies(ldk_monolithic print_options ldk_engine_metadata ldk_script_compiler)
  ldk_engine_target_defaults(ldk_monolithic)
  target_include_directories(
    ldk_monolithic PRIVATE "${LDK_ENGINE_METADATA_DIR}")
  target_compile_definitions(ldk_monolithic PRIVATE LDK_MONOLITHIC)

  ldk_target_output_dirs(ldk_monolithic
    RUNTIME "${OPTION_GAME_DIR}/bin/$<CONFIG>"
    LIBRARY "${OPTION_GAME_DIR}/bin/$<CONFIG>"
    ARCHIVE "${OPTION_GAME_DIR}/bin/$<CONFIG>"
  )

  ldk_game_build(
    TARGET game_static
    TYPE STATIC
    ENGINE_TARGET ldk_monolithic
    SOURCES ${LDK_GAME_SOURCES} "src/ldk_game_metadata.c"
    COMPONENT_DIRS ${LDK_GAME_COMPONENT_DIRS}
    SYSTEM_DIRS ${LDK_GAME_SYSTEM_DIRS}
    INCLUDE_DIRS ${LDK_GAME_INCLUDE_DIRS}
    DEFINITIONS
    ${LDK_GAME_DEFINITIONS}
    LDK_MONOLITHIC
    LIBRARIES ${LDK_GAME_LIBRARIES}
    OUTPUT_DIR "${OPTION_GAME_DIR}/bin/$<CONFIG>"
  )

  add_executable(ldk_launcher src/launcher/ldk_app_launcher.c)
  ldk_target_defaults(ldk_launcher)
  ldk_target_dpi_aware(ldk_launcher)

  target_include_directories(ldk_launcher PRIVATE
    ${INCLUDE_DIR}
  )

  target_compile_definitions(ldk_launcher PRIVATE
    LDK_MONOLITHIC
  )

  target_link_libraries(ldk_launcher PRIVATE
    ldk_monolithic
    game_static
  )

  ldk_target_output_dirs(ldk_launcher
    RUNTIME "${OPTION_GAME_DIR}/bin/$<CONFIG>"
    LIBRARY "${OPTION_GAME_DIR}/bin/$<CONFIG>"
    ARCHIVE "${OPTION_GAME_DIR}/bin/$<CONFIG>"
  )

  ldk_game_project_file_resolve(LDK_GAME_PROJECT_FILE)
  ldk_game_packages_target_add(ldk_game_packages
    "${OPTION_GAME_DIR}/runtree"
    "${OPTION_GAME_DIR}/bin/$<CONFIG>"
    "${LDK_GAME_PROJECT_FILE}"
  )
  if (TARGET ldk_game_packages)
    add_dependencies(ldk_launcher ldk_game_packages)
  endif()
endif()

# --- TESTS ------------------------------------------------------------------
if (OPTION_BUILD_TESTS AND TARGET ldk)
  ldk_test_build(TARGET test_ldk_project_cmake_cache SOURCES src/tests/test_ldk_project_cmake_cache.c)
  ldk_test_build(TARGET test_ldk_editor_schematics_layout SOURCES src/tests/test_ldk_editor_schematics_layout.c)
  ldk_test_build(TARGET test_ldk_editor_schematics_regions SOURCES src/tests/test_ldk_editor_schematics_regions.c)
  ldk_test_build(TARGET test_ldk_editor_undo SOURCES src/tests/test_ldk_editor_undo.c src/editor/undo/ldk_editor_undo.c)
  target_include_directories(test_ldk_editor_undo PRIVATE "${LDK_ROOT_DIR}/src/editor")
  ldk_test_build(TARGET test_stdx_hashtable SOURCES src/tests/test_stdx_hashtable.c)
  ldk_test_build(TARGET creature_ik SOURCES src/tests/test_ldk_creature_ik.c src/ldk_creature_ik.c)
  ldk_test_build(TARGET curve SOURCES src/tests/test_ldk_curve.c)
  ldk_test_build(TARGET creature_chain SOURCES src/tests/test_ldk_creature_chain.c)
  ldk_test_build(TARGET mesh_geometry SOURCES src/tests/test_ldk_mesh_geometry.c)
  ldk_test_build(TARGET test_module_entity SOURCES src/tests/test_ldk_entity.c)
  ldk_test_build(TARGET test_module_component SOURCES src/tests/test_ldk_component.c)
  ldk_test_build(TARGET test_module_system SOURCES src/tests/test_ldk_system.c)
  # Standalone action evaluator test: supplies synthetic platform snapshots.
  add_executable(test_ldk_input_action
    src/tests/test_ldk_input_action.c src/ldk_input_action.c
    src/component/ldk_character_controller.c
    src/system/ldk_character_controller_system.c)
  ldk_target_defaults(test_ldk_input_action)
  target_compile_definitions(test_ldk_input_action PRIVATE LDK_ENGINE)
  target_include_directories(test_ldk_input_action PRIVATE ${INCLUDE_DIR})
  ldk_target_output_dirs(test_ldk_input_action RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_input_action ALL
    COMMAND $<TARGET_FILE:test_ldk_input_action>
    COMMENT "Testing $<TARGET_FILE:test_ldk_input_action>"
    DEPENDS test_ldk_input_action)
  # Standalone spring arm test: real component/system with synthetic transforms.
  add_executable(test_ldk_spring_arm
    src/tests/test_ldk_spring_arm.c
    src/component/ldk_spring_arm.c src/system/ldk_spring_arm_system.c)
  ldk_target_defaults(test_ldk_spring_arm)
  target_compile_definitions(test_ldk_spring_arm PRIVATE LDK_ENGINE)
  target_include_directories(test_ldk_spring_arm PRIVATE ${INCLUDE_DIR})
  ldk_target_output_dirs(test_ldk_spring_arm RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_spring_arm ALL
    COMMAND $<TARGET_FILE:test_ldk_spring_arm>
    COMMENT "Testing $<TARGET_FILE:test_ldk_spring_arm>"
    DEPENDS test_ldk_spring_arm)
  # Standalone occlusion reveal component test.
  add_executable(test_ldk_occlusion_reveal
    src/tests/test_ldk_occlusion_reveal.c src/component/ldk_occlusion_reveal.c)
  ldk_target_defaults(test_ldk_occlusion_reveal)
  target_compile_definitions(test_ldk_occlusion_reveal PRIVATE LDK_ENGINE)
  target_include_directories(test_ldk_occlusion_reveal PRIVATE ${INCLUDE_DIR})
  ldk_target_output_dirs(test_ldk_occlusion_reveal RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_occlusion_reveal ALL
    COMMAND $<TARGET_FILE:test_ldk_occlusion_reveal>
    COMMENT "Testing $<TARGET_FILE:test_ldk_occlusion_reveal>"
    DEPENDS test_ldk_occlusion_reveal)
  # Standalone Collider test: exercises CPU geometry without a renderer.
  add_executable(test_ldk_collider
    src/tests/test_ldk_collider.c src/component/ldk_collider.c)
  ldk_target_defaults(test_ldk_collider)
  target_compile_definitions(test_ldk_collider PRIVATE LDK_ENGINE)
  target_include_directories(test_ldk_collider PRIVATE ${INCLUDE_DIR})
  ldk_target_output_dirs(test_ldk_collider RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_collider ALL
    COMMAND $<TARGET_FILE:test_ldk_collider>
    COMMENT "Testing $<TARGET_FILE:test_ldk_collider>"
    DEPENDS test_ldk_collider)
  # Standalone CPU spatial queries with synthetic ECS and actual geometry.
  add_executable(test_ldk_spatial_query
    src/tests/test_ldk_spatial_query.c src/ldk_raycast.c
    src/ldk_spatial_query.c src/component/ldk_collider.c
    src/component/ldk_character_movement.c
    src/system/ldk_character_movement_system.c)
  ldk_target_defaults(test_ldk_spatial_query)
  target_compile_definitions(test_ldk_spatial_query PRIVATE LDK_ENGINE LDK_MONOLITHIC)
  target_include_directories(test_ldk_spatial_query PRIVATE ${INCLUDE_DIR})
  ldk_target_output_dirs(test_ldk_spatial_query RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_spatial_query ALL
    COMMAND $<TARGET_FILE:test_ldk_spatial_query>
    COMMENT "Testing $<TARGET_FILE:test_ldk_spatial_query>"
    DEPENDS test_ldk_spatial_query)

  # Standalone Collider gizmo test: synthetic ECS and renderer submissions.
  add_executable(test_ldk_editor_collider_gizmo
    src/tests/test_ldk_editor_collider_gizmo.c
    src/editor/ldk_editor_collider_gizmo.c
    src/component/ldk_collider.c src/ldk_debug_draw.c)
  ldk_target_defaults(test_ldk_editor_collider_gizmo)
  target_compile_definitions(test_ldk_editor_collider_gizmo PRIVATE
    LDK_ENGINE LDK_EDITOR LDK_MONOLITHIC)
  target_include_directories(test_ldk_editor_collider_gizmo PRIVATE
    ${INCLUDE_DIR} "${LDK_ROOT_DIR}/src")
  ldk_target_output_dirs(test_ldk_editor_collider_gizmo RUNTIME "${LDK_OUTPUT_DIR}")
  add_custom_target(test_test_ldk_editor_collider_gizmo ALL
    COMMAND $<TARGET_FILE:test_ldk_editor_collider_gizmo>
    COMMENT "Testing $<TARGET_FILE:test_ldk_editor_collider_gizmo>"
    DEPENDS test_ldk_editor_collider_gizmo)
  ldk_test_build(TARGET test_ldk_script SOURCES src/tests/test_ldk_script.c)
  target_compile_definitions(test_ldk_script PRIVATE LDK_EDITOR)
  ldk_script_runtime_test(test_ldk_script)
  ldk_test_build(TARGET test_ldk_comet SOURCES src/tests/test_ldk_comet.c ${LDK_COMET_SOURCES})
  target_compile_definitions(test_ldk_comet PRIVATE
    LDK_COMET_TEST_FIXTURE=\"${CMAKE_CURRENT_SOURCE_DIR}/src/tests/comet_fixture.h\"
    LDK_COMET_TEST_OUTPUT=\"${CMAKE_CURRENT_BINARY_DIR}/comet_test_generated_$<CONFIG>.h\")
  ldk_test_build(TARGET test_module_transform SOURCES src/tests/test_ldk_transform.c)
  ldk_test_build(TARGET test_module_rhi SOURCES src/tests/test_ldk_rhi.c)
  ldk_test_build(TARGET test_material SOURCES src/tests/test_ldk_material.c)
  ldk_test_build(TARGET test_line SOURCES src/tests/test_ldk_line.c)
  ldk_test_build(TARGET test_trail SOURCES src/tests/test_ldk_trail.c)
  ldk_test_build(TARGET test_texture_atlas SOURCES src/tests/test_ldk_texture_atlas.c)
  ldk_test_build(TARGET test_terrain_data SOURCES src/tests/test_ldk_terrain_data.c)
  ldk_test_build(TARGET test_terrain_component_scene SOURCES src/tests/test_ldk_terrain_component_scene.c)
  ldk_test_build(TARGET test_ldk_image_png SOURCES src/tests/test_ldk_image_png.c)
  ldk_test_build(TARGET test_terrain_surface SOURCES src/tests/test_ldk_terrain_surface.c)
  ldk_test_build(TARGET test_water SOURCES src/tests/test_ldk_water.c)
  ldk_test_build(TARGET test_material_io SOURCES src/tests/test_ldk_material_io.c)
  ldk_test_build(TARGET test_material_asset SOURCES src/tests/test_ldk_material_asset.c)
  ldk_test_build(TARGET test_package SOURCES src/tests/test_ldk_package.c)
  ldk_test_build(TARGET test_asset_source SOURCES src/tests/test_ldk_asset_source.c)
  ldk_test_build(TARGET test_prefab_asset SOURCES src/tests/test_ldk_prefab_asset.c)
  ldk_test_build(TARGET test_jobs SOURCES src/tests/test_ldk_jobs.c)
  ldk_test_build(TARGET test_raycast SOURCES src/tests/test_ldk_raycast.c)
  ldk_test_build(TARGET test_ui_theme_io SOURCES src/tests/test_ldk_ui_theme_io.c)
endif()
