cmake_minimum_required(VERSION 4.3)
project(ldk_script_test_fixture C)
# The test runner emits fixture.c and fixture.h into this independent build
# directory. Configuring it once avoids rebuilding the parent engine project.
set(source "${CMAKE_CURRENT_BINARY_DIR}/fixture.c")
set(header "${CMAKE_CURRENT_BINARY_DIR}/fixture.h")
set_source_files_properties("${source}" "${header}" PROPERTIES GENERATED TRUE)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/candidate")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ldk_script_units.inc"
  CONTENT "LDK_SCRIPT_UNIT(fixture)\n" @ONLY)
add_library(fixture SHARED "${source}" "${header}"
  "${LDK_ROOT}/src/ldk_script_bundle.c")
set_target_properties(fixture PROPERTIES PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/out/$<CONFIG>"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/out/$<CONFIG>")
target_compile_features(fixture PRIVATE c_std_11)
target_compile_definitions(fixture PRIVATE LDK_SCRIPTS_DLL LDK_EDITOR)
target_include_directories(fixture PRIVATE "${LDK_ROOT}/include"
  "${LDK_ROOT}/src" "${CMAKE_CURRENT_BINARY_DIR}")
if(UNIX)
  target_link_libraries(fixture PRIVATE m)
endif()
