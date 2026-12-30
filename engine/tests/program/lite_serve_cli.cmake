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
check_cli(0 "strata [0-9]" generate -V)
check_cli(2 "--expert-support wants" --expert-support 1,2,3)
check_cli(0 "flash_next" --geometry)
check_cli(0 "qwen4exp" --families)
check_cli(2 "requires --serve" --pack missing)
check_cli(2 "--ram-keep-gib needs N >= 0" --serve --ram-keep-gib -1)
check_cli(2 "--gpu needs a value" --serve --gpu)
check_cli(2 "--tokens is not supported" --tokens 1,2)
check_cli(2 "--tokens-file is not supported" --serve --tokens-file missing)
check_cli(2 "--max-new is not supported" --serve --max-new 1)
check_cli(2 "unknown argument" --serve --dump-logits unused)

# Explicit placements must fail before CUDA initialization, including a same-device split.
check_cli(2 "all layers on one GPU" --serve --layer-split 12)
check_cli(2 "all layers on one GPU" --serve --layer-split 12 --split-device 0)
check_cli(2 "all layers on one GPU" --serve --layer-split auto --split-device 1)
check_cli(2 "all layers on one GPU" --serve --split-device 1)

# Use the next startup diagnostic to check accepted configurations without a GPU or pack.
set(ENV{STRATA_EXP_MODE} "99")
check_cli(2 "invalid STRATA_EXP_MODE" --serve)
check_cli(2 "invalid STRATA_EXP_MODE" --serve --layer-split auto --split-skip-if-fits)
