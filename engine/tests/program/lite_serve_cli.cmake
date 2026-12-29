# No model needed. Check the diagnostic too, so a broken binary cannot pass.
function(check_cli status pattern)
  execute_process(COMMAND "${ENGINE}" ${ARGN}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 15)
  if(NOT "${rc}" STREQUAL "${status}" OR NOT "${out}${err}" MATCHES "${pattern}")
    message(FATAL_ERROR "${ARGN} returned ${rc}: ${out}${err}")
  endif()
endfunction()

check_cli(0 "strata --serve" --help)
check_cli(0 "strata [0-9]" --version)
check_cli(0 "flash_next" --geometry)
check_cli(0 "qwen4exp" --families)
check_cli(2 "requires --serve" --pack missing)
check_cli(2 "--tokens is not supported" --tokens 1,2)
check_cli(2 "--tokens-file is not supported" --serve --tokens-file missing)
check_cli(2 "--max-new is not supported" --serve --max-new 1)
check_cli(2 "unknown argument" --serve --dump-logits unused)
