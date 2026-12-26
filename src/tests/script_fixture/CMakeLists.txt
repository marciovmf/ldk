cmake_minimum_required(VERSION 4.3)
project(ldk_script_test_fixture C)

# The test runner writes the canonical graphs and this manifest before
# invoking the build once. CMake regenerates when the manifest changes.
set(manifest "${CMAKE_CURRENT_BINARY_DIR}/fixtures.txt")
if(NOT EXISTS "${manifest}")
  file(WRITE "${manifest}" "")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${manifest}" "${LDK_TEST_INPUTS}")
file(STRINGS "${manifest}" units)
file(STRINGS "${LDK_TEST_INPUTS}" metadata)
list(FILTER metadata EXCLUDE REGEX "^\\[.*\\]$")
set(index "")
set(sources)
foreach(name IN LISTS units)
  if(NOT name MATCHES "^fixture_[0-9]+$")
    message(FATAL_ERROR "Invalid script test fixture name: ${name}")
  endif()
  set(script "${CMAKE_CURRENT_BINARY_DIR}/${name}.script")
  set(source "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
  set(header "${CMAKE_CURRENT_BINARY_DIR}/${name}.h")
  add_custom_command(OUTPUT "${source}" "${header}"
    COMMAND "${LDK_TEST_COMPILER}" --inputs "${LDK_TEST_INPUTS}"
      --emit-c "${script}" "${source}" --asset "${name}.script" --name "${name}"
    DEPENDS "${script}" "${LDK_TEST_COMPILER}" "${LDK_TEST_INPUTS}" ${metadata}
    VERBATIM)
  string(APPEND index "LDK_SCRIPT_UNIT(${name})\n")
  list(APPEND sources "${source}" "${header}")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ldk_script_units.inc"
  CONTENT "${index}" @ONLY)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fixture_math.c"
  CONTENT "#define X_IMPL_MATH\n#include <stdx/stdx_math.h>\n" @ONLY)
add_library(fixture SHARED "${CMAKE_CURRENT_BINARY_DIR}/fixture_math.c" ${sources} "${LDK_ROOT}/src/ldk_script_bundle.c")
set_target_properties(fixture PROPERTIES PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/out/$<CONFIG>"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/out/$<CONFIG>")
target_compile_features(fixture PRIVATE c_std_11)
target_compile_definitions(fixture PRIVATE LDK_SCRIPTS_DLL LDK_EDITOR LDK_SHAREDLIB)
target_include_directories(fixture PRIVATE "${LDK_ROOT}/include"
  "${LDK_ROOT}/src" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(fixture PRIVATE "${LDK_TEST_ENGINE_LIBRARY}")
if(UNIX)
  target_link_libraries(fixture PRIVATE m)
endif()
