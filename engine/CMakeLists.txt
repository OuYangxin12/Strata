# Trimmed CMake entry point for DeepSeek-V4.1-Flash-1214 (strata-dsv41)
# Target hardware: NVIDIA RTX 4090D (Ada Lovelace, sm_89, 24 GB VRAM) +
#                  AMD Ryzen 9 9950X (x86-64 Zen 5, 16-core AVX-512) + 64 GB DDR5 + NVMe SSD
# Primary OS: Windows 11 Native (MSVC + CUDA 12/13); secondary: WSL2 / Linux (GCC + CUDA).
# 100% cleanroom: zero ggml, zero llama.cpp, zero HIP / Metal / SYCL / ARM NEON / sm_120.

cmake_minimum_required(VERSION 3.24)
project(strata-dsv41 VERSION 0.1.93 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Default specifically to RTX 4090D (sm_89) for fast single-arch builds and zero fatbin bloat.
option(STRATA_ENABLE_CUDA "Build the CUDA strata-dsv41 engine binary" ON)
option(STRATA_BUILD_TESTS "Build DS41 host (and CUDA if enabled) unit tests" OFF)
if(STRATA_ENABLE_CUDA)
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES OR CMAKE_CUDA_ARCHITECTURES STREQUAL "")
    set(CMAKE_CUDA_ARCHITECTURES "89" CACHE STRING "CUDA architecture (RTX 4090D = sm_89)" FORCE)
  endif()
  if(MSVC AND NOT DEFINED CMAKE_CUDA_RUNTIME_LIBRARY)
    set(CMAKE_CUDA_RUNTIME_LIBRARY Shared)
  endif()
  enable_language(CUDA)
  set(CMAKE_CUDA_STANDARD 20)
  set(CMAKE_CUDA_STANDARD_REQUIRED ON)
  set(CMAKE_CUDA_EXTENSIONS OFF)
  find_package(CUDAToolkit REQUIRED)
endif()

add_compile_definitions(STRATA_VERSION="${PROJECT_VERSION}")
find_package(Threads REQUIRED)

set(_eng "${CMAKE_CURRENT_SOURCE_DIR}")
set(_ds4 "${_eng}/src/dsv41")
set(_sq  "${_eng}")

# ---------------------------------------------------------------------------
# 1. Cleanroom quantization library (x86-64 AVX / AVX2 / AVX-512 runtime dispatch)
# ---------------------------------------------------------------------------
add_library(strata_quant STATIC
  "${_sq}/src/quant/types.cpp"
  "${_sq}/src/quant/isa.cpp"
  "${_sq}/src/quant/dispatch.cpp"
  "${_sq}/src/quant/selfcheck.cpp"
  "${_sq}/src/quant/act_ref.cpp"
  "${_sq}/src/quant/dot_generic.cpp"
  "${_sq}/src/quant/dequant.cpp"
  "${_sq}/src/quant/x86/dot_avx.cpp"
  "${_sq}/src/quant/x86/act_avx.cpp"
  "${_sq}/src/quant/x86/dot_avx2.cpp"
  "${_sq}/src/quant/x86/act_avx2.cpp"
  "${_sq}/src/quant/x86/dot_avx512.cpp"
  "${_sq}/src/quant/x86/act_avx512.cpp"
  "${_sq}/src/quant/sk_dispatch.cpp"
  "${_sq}/src/quant/sk_codecs_base.cpp"
  "${_sq}/src/quant/x86/sk_codecs_avx2.cpp"
  "${_sq}/src/quant/x86/sk_codecs_avx512.cpp"
)
target_include_directories(strata_quant
  PUBLIC  "${_sq}/include"
  PRIVATE "${_sq}/src/quant"
)
target_compile_definitions(strata_quant PRIVATE STRATA_QUANT_X86_TIERS=1 STRATA_SK_X86_TIERS=1)

if(MSVC)
  target_compile_options(strata_quant PRIVATE /utf-8)
  set_source_files_properties(
    "${_sq}/src/quant/x86/sk_codecs_avx2.cpp"
    "${_sq}/src/quant/x86/dot_avx2.cpp"
    "${_sq}/src/quant/x86/act_avx2.cpp"
    PROPERTIES COMPILE_OPTIONS "/arch:AVX2"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/dot_avx.cpp"
    "${_sq}/src/quant/x86/act_avx.cpp"
    PROPERTIES COMPILE_OPTIONS "/arch:AVX"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/sk_codecs_avx512.cpp"
    "${_sq}/src/quant/x86/dot_avx512.cpp"
    "${_sq}/src/quant/x86/act_avx512.cpp"
    PROPERTIES COMPILE_OPTIONS "/arch:AVX512"
  )
else()
  set_source_files_properties(
    "${_sq}/src/quant/dot_generic.cpp"
    "${_sq}/src/quant/act_ref.cpp"
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off"
  )
  set_source_files_properties(
    "${_sq}/src/quant/sk_codecs_base.cpp"
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-mno-avx;-mno-avx2;-mno-fma;-mno-f16c"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/sk_codecs_avx2.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-ffp-contract=off"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/sk_codecs_avx512.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx2;-mfma;-mf16c;-ffp-contract=off"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/dot_avx2.cpp"
    "${_sq}/src/quant/x86/act_avx2.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-ffp-contract=fast"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/dot_avx.cpp"
    "${_sq}/src/quant/x86/act_avx.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx;-mno-avx2;-mno-fma;-mno-f16c;-ffp-contract=fast"
  )
  set_source_files_properties(
    "${_sq}/src/quant/x86/dot_avx512.cpp"
    "${_sq}/src/quant/x86/act_avx512.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx2;-mfma;-mf16c;-ffp-contract=fast"
  )
endif()

# ---------------------------------------------------------------------------
# 2. DS41 host-only library (Q1_0 CPU kernels + Direct-GGUF / 3-format Engram)
# ---------------------------------------------------------------------------
if(MSVC)
  set_source_files_properties("${_ds4}/ds4_q10_cpu_avx2.cpp"   PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
  set_source_files_properties("${_ds4}/ds4_q10_cpu_avx512.cpp" PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
else()
  set_source_files_properties("${_ds4}/ds4_q10_cpu.cpp"
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
  set_source_files_properties("${_ds4}/ds4_q10_cpu_avx2.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-ffp-contract=off")
  set_source_files_properties("${_ds4}/ds4_q10_cpu_avx512.cpp"
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx2;-mfma;-mf16c;-ffp-contract=off")
endif()

add_library(strata_dsv41_host STATIC
  "${_ds4}/ds4_q10_cpu.cpp"
  "${_ds4}/ds4_q10_cpu_avx2.cpp"
  "${_ds4}/ds4_q10_cpu_avx512.cpp"
  "${_ds4}/ds4_gg_cpu.cpp"
  "${_ds4}/ds4_iq_cpu.cpp"
  "${_ds4}/ds4_direct_gguf.cpp"
)
target_include_directories(strata_dsv41_host PUBLIC
  "${_ds4}"
  "${_eng}/include"
)
target_link_libraries(strata_dsv41_host PUBLIC strata_quant Threads::Threads)
if(MSVC)
  target_compile_options(strata_dsv41_host PRIVATE /utf-8)
endif()

# ---------------------------------------------------------------------------
# 3. CUDA sm_89 engine targets (strata_dsv41_kernels + strata-dsv41)
# ---------------------------------------------------------------------------
if(STRATA_ENABLE_CUDA)
  add_library(strata_dsv41_kernels STATIC
    "${_ds4}/vendor/exl3.cu"
    "${_ds4}/vendor/exl3_legacy.cu"
    "${_ds4}/vendor/sampler.cu"
    "${_ds4}/vendor/moe_win.cu"
    "${_ds4}/vendor/exl3_cpu.cpp"
  )
  target_include_directories(strata_dsv41_kernels PUBLIC
    "${_eng}/include"
    "${_ds4}"
  )
  target_compile_options(strata_dsv41_kernels PRIVATE
    $<$<COMPILE_LANGUAGE:CUDA>:--expt-relaxed-constexpr>
    $<$<AND:$<COMPILE_LANGUAGE:CUDA>,$<CXX_COMPILER_ID:MSVC>>:-Xcompiler=/utf-8>
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:MSVC>>:/utf-8>
  )
  target_link_libraries(strata_dsv41_kernels PUBLIC CUDA::cudart)

  execute_process(
    COMMAND git -C "${_eng}" rev-parse --short=9 HEAD
    OUTPUT_VARIABLE STRATA_BUILD_ID
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
  )
  if(NOT STRATA_BUILD_ID)
    set(STRATA_BUILD_ID "dsv41-4090d")
  endif()

  add_executable(strata-dsv41
    "${_ds4}/ds4_main.cpp"
    "${_ds4}/ds4_model.cu"
    "${_ds4}/ds4_kernels.cu"
    "${_ds4}/ds4_vision.cu"
    "${_ds4}/ds4_gguf.cu"
    "${_ds4}/ds4_gguf_cpu.cpp"
    "${_ds4}/ds4_iq.cu"
    "${_ds4}/ds4_packinfo.cpp"
    "${_eng}/src/platform/io_priority.cpp"
  )
  set_source_files_properties("${_ds4}/ds4_main.cpp"
    PROPERTIES COMPILE_DEFINITIONS "DS4_BUILD_ID=\"${STRATA_BUILD_ID}\"")
  target_include_directories(strata-dsv41 PRIVATE
    "${_ds4}"
    "${_eng}/include"
  )
  target_compile_options(strata-dsv41 PRIVATE
    $<$<COMPILE_LANGUAGE:CUDA>:--expt-relaxed-constexpr>
    $<$<AND:$<COMPILE_LANGUAGE:CUDA>,$<CXX_COMPILER_ID:MSVC>>:-Xcompiler=/utf-8>
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:MSVC>>:/utf-8>
  )
  target_link_libraries(strata-dsv41 PRIVATE
    strata_dsv41_host
    strata_dsv41_kernels
    CUDA::cudart
    CUDA::cublas
    Threads::Threads
  )
  if(NOT WIN32 AND CMAKE_DL_LIBS)
    target_link_libraries(strata-dsv41 PRIVATE ${CMAKE_DL_LIBS})
  endif()
  if(MSVC)
    target_sources(strata-dsv41 PRIVATE "${_eng}/cmake/strata-utf8.manifest")
  endif()
  set_target_properties(strata-dsv41 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()

# ---------------------------------------------------------------------------
# 4. Unit tests (enable with -DSTRATA_BUILD_TESTS=ON)
# ---------------------------------------------------------------------------
if(STRATA_BUILD_TESTS)
  enable_testing()

  add_executable(ds4_q10_test "${_eng}/tests/dsv41/ds4_q10_test.cpp")
  target_link_libraries(ds4_q10_test PRIVATE strata_dsv41_host)
  if(MSVC)
    target_compile_options(ds4_q10_test PRIVATE /utf-8)
  endif()
  set_target_properties(ds4_q10_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME ds4_q10_test COMMAND ds4_q10_test)

  add_executable(ds4_mv_arch_test "${_eng}/tests/dsv41/ds4_mv_arch_test.cpp")
  target_include_directories(ds4_mv_arch_test PRIVATE "${_ds4}" "${_eng}/include")
  if(MSVC)
    target_compile_options(ds4_mv_arch_test PRIVATE /utf-8)
  endif()
  set_target_properties(ds4_mv_arch_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME ds4_mv_arch_test COMMAND ds4_mv_arch_test)

  if(WIN32)
    add_executable(ds4_engram_overlapped_test "${_eng}/tests/dsv41/ds4_engram_overlapped_test.cpp")
    target_include_directories(ds4_engram_overlapped_test PRIVATE "${_ds4}" "${_eng}/include")
    target_compile_options(ds4_engram_overlapped_test PRIVATE /utf-8)
    target_link_libraries(ds4_engram_overlapped_test PRIVATE Threads::Threads)
    set_target_properties(ds4_engram_overlapped_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME ds4_engram_overlapped_test COMMAND ds4_engram_overlapped_test)
  endif()

  if(STRATA_ENABLE_CUDA)
    add_executable(ds4_q10_cuda_test
      "${_eng}/tests/dsv41/ds4_q10_cuda_test.cu"
      "${_ds4}/ds4_iq.cu"
      "${_ds4}/ds4_gguf.cu"
      "${_ds4}/ds4_kernels.cu"
    )
    target_include_directories(ds4_q10_cuda_test PRIVATE "${_ds4}" "${_eng}/include")
    target_compile_options(ds4_q10_cuda_test PRIVATE
      $<$<COMPILE_LANGUAGE:CUDA>:--expt-relaxed-constexpr>
      $<$<AND:$<COMPILE_LANGUAGE:CUDA>,$<CXX_COMPILER_ID:MSVC>>:-Xcompiler=/utf-8>
      $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:MSVC>>:/utf-8>
    )
    target_link_libraries(ds4_q10_cuda_test PRIVATE
      strata_dsv41_host
      strata_dsv41_kernels
      CUDA::cudart
      Threads::Threads
    )
    set_target_properties(ds4_q10_cuda_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME ds4_q10_cuda_test COMMAND ds4_q10_cuda_test)
    set_tests_properties(ds4_q10_cuda_test PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()
