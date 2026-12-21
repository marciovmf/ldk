# A valid graph can still fail lowering (the event argument belongs to a
# different handler). Emission must fail instead of producing fallback code.
execute_process(COMMAND "${compiler}" --inputs "${inputs}" --check "${fixture}"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR "Invalid failure fixture: ${output}${error}")
endif()

file(MAKE_DIRECTORY "${output_dir}")
set(path "${output_dir}/rejected.c")
file(WRITE "${path}" "previous output\n")
execute_process(COMMAND "${compiler}" --inputs "${inputs}"
  --emit-c "${fixture}" "${path}" --name rejected
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
file(READ "${path}" content)
if(NOT result STREQUAL "1" OR NOT error MATCHES "event argument outside handler"
    OR NOT content STREQUAL "previous output\n" OR EXISTS "${path}.tmp")
  message(FATAL_ERROR "C emission did not reject the graph atomically: ${output}${error}")
endif()
file(REMOVE "${path}")
