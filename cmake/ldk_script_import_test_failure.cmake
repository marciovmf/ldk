# Exercise compiler diagnostics without altering checked-in script assets.
file(MAKE_DIRECTORY "${output_dir}")
foreach(unit caller facade library)
  file(COPY_FILE "${fixture}/${unit}.script" "${output_dir}/${unit}.script")
endforeach()
file(COPY_FILE "${fixture}/test.ldk" "${output_dir}/test.ldk")

function(expect_failure expected)
  execute_process(COMMAND "${compiler}" --inputs "${inputs}"
    --root "${output_dir}" --registry "${output_dir}/test.ldk" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT result STREQUAL "1" OR NOT error MATCHES "${expected}")
    message(FATAL_ERROR "Expected '${expected}': ${output}${error}")
  endif()
endfunction()

set(caller "${output_dir}/caller.script")
set(library "${output_dir}/library.script")
file(READ "${library}" original)
string(REPLACE "\r\n" "\n" original "${original}")
string(REPLACE "name: \"Nested\"\n      public: 1" "name: \"Nested\"" private "${original}")
file(WRITE "${library}" "${private}")
expect_failure("missing, private or has a changed signature" --check "${caller}")

string(REPLACE "out_0_name: \"Result\"" "out_0_name: \"Changed\"" changed "${original}")
file(WRITE "${library}" "${changed}")
expect_failure("missing, private or has a changed signature" --check "${caller}")

file(COPY_FILE "${fixture}/stateful.script" "${library}")
expect_failure("depends on persistent variables" --check "${caller}")

file(WRITE "${library}" "${original}")
file(READ "${output_dir}/facade.script" facade)
string(REPLACE "\r\n" "\n" facade "${facade}")
# Make the first imported declaration refer back to the facade itself.
string(REPLACE "11111111111111111111111111111111" "22222222222222222222222222222222" cycle "${facade}")
file(WRITE "${output_dir}/facade.script" "${cycle}")
expect_failure("Circular script import" --check "${caller}")
file(WRITE "${output_dir}/facade.script" "${facade}")

file(WRITE "${output_dir}/units.txt" "caller\t${caller}\n")
expect_failure("not in this build's unit manifest"
  --emit-c "${caller}" "${output_dir}/caller.c" --name caller
  --units "${output_dir}/units.txt")
expect_failure("requires --units"
  --emit-c "${caller}" "${output_dir}/caller.c" --name caller)
file(REMOVE_RECURSE "${output_dir}")
