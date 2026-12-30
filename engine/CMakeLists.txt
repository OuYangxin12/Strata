# Trimmed CMake entry point for Qwen3.8-Flash-Next (strata)
# Target hardware: NVIDIA RTX 4090D (Ada Lovelace, sm_89, 24 GB VRAM) +
#                  AMD Ryzen 9 9950X (x86-64 Zen 5, 16-core AVX-512) + 64 GB DDR5 + NVMe SSD
# Primary OS: Windows 11 Native (MSVC + CUDA 12/13); secondary: WSL2 / Linux (GCC + CUDA).
# Own CPU quant stack (STRATA_OWN_CPU_QUANT=ON): zero ggml/llama.cpp library linkage,
# zero HIP / Metal / SYCL / ARM NEON / Blackwell sm_120.

cmake_minimum_required(VERSION 3.24)
project(strata VERSION 0.1.93 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(STRATA_ENABLE_CUDA "Build the CUDA strata engine binary" ON)
option(STRATA_BUILD_TESTS "Build Qwen3.8 host CPU unit tests (zero ggml)" OFF)

add_compile_definitions(STRATA_VERSION="${PROJECT_VERSION}")
find_package(Threads REQUIRED)

if(MSVC)
  add_compile_options(
    $<$<COMPILE_LANGUAGE:CXX>:/utf-8>
  )
endif()

if(STRATA_ENABLE_CUDA)
  add_compile_definitions(
    STRATA_RTX30_CUDA=1
    STRATA_VERIFY_MAX_T=8
    STRATA_Q6K_EXPERTS=1
  )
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
  if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/utf-8>)
  endif()
  set(_strata_gpu_runtime_target CUDA::cudart)
  set(_strata_gpu_blas_target CUDA::cublas)
  if(TARGET CUDA::cublasLt AND CMAKE_CUDA_COMPILER_VERSION VERSION_GREATER_EQUAL 12.8)
    list(APPEND _strata_gpu_blas_target CUDA::cublasLt)
    add_compile_definitions(STRATA_CUBLASLT_MXFP8=1)
    message(STATUS "Strata: CUDA ${CMAKE_CUDA_COMPILER_VERSION} cuBLASLt MXFP8 dense prefill enabled")
  endif()
  set(_strata_gpu_include_directories ${CMAKE_CUDA_TOOLKIT_INCLUDE_DIRECTORIES})
  message(STATUS "Strata: CUDA enabled, arch=${CMAKE_CUDA_ARCHITECTURES}")
endif()

set(_eng "${CMAKE_CURRENT_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# 1. Strata own quantization layer (x86-64 AVX / AVX2 / AVX-512, zero ggml)
# ---------------------------------------------------------------------------
add_library(strata_quant STATIC
  src/quant/types.cpp
  src/quant/isa.cpp
  src/quant/dispatch.cpp
  src/quant/selfcheck.cpp
  src/quant/act_ref.cpp
  src/quant/dot_generic.cpp
  src/quant/dequant.cpp
  src/quant/x86/dot_avx.cpp
  src/quant/x86/act_avx.cpp
  src/quant/x86/dot_avx2.cpp
  src/quant/x86/act_avx2.cpp
  src/quant/x86/dot_avx512.cpp
  src/quant/x86/act_avx512.cpp
  src/quant/sk_dispatch.cpp
  src/quant/sk_codecs_base.cpp
  src/quant/x86/sk_codecs_avx2.cpp
  src/quant/x86/sk_codecs_avx512.cpp
)
target_include_directories(strata_quant
  PUBLIC  "${_eng}/include"
  PRIVATE "${_eng}/src/quant"
)
target_compile_definitions(strata_quant PRIVATE STRATA_QUANT_X86_TIERS=1 STRATA_SK_X86_TIERS=1)

if(MSVC)
  set_source_files_properties(
    src/quant/x86/sk_codecs_avx2.cpp
    src/quant/x86/dot_avx2.cpp
    src/quant/x86/act_avx2.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX2"
  )
  set_source_files_properties(
    src/quant/x86/dot_avx.cpp
    src/quant/x86/act_avx.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX"
  )
  set_source_files_properties(
    src/quant/x86/sk_codecs_avx512.cpp
    src/quant/x86/dot_avx512.cpp
    src/quant/x86/act_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX512"
  )
else()
  set_source_files_properties(
    src/quant/dot_generic.cpp
    src/quant/act_ref.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off"
  )
  set_source_files_properties(
    src/quant/sk_codecs_base.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-mno-avx;-mno-avx2;-mno-fma;-mno-f16c"
  )
  set_source_files_properties(
    src/quant/x86/sk_codecs_avx2.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-ffp-contract=off"
  )
  set_source_files_properties(
    src/quant/x86/sk_codecs_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx2;-mfma;-mf16c;-ffp-contract=off"
  )
  set_source_files_properties(
    src/quant/x86/dot_avx2.cpp
    src/quant/x86/act_avx2.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-ffp-contract=fast"
  )
  set_source_files_properties(
    src/quant/x86/dot_avx.cpp
    src/quant/x86/act_avx.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx;-mno-avx2;-mno-fma;-mno-f16c;-ffp-contract=fast"
  )
  set_source_files_properties(
    src/quant/x86/dot_avx512.cpp
    src/quant/x86/act_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx2;-mfma;-mf16c;-ffp-contract=fast"
  )
endif()

# ---------------------------------------------------------------------------
# 2. Speculation components (no GPU required)
# ---------------------------------------------------------------------------
add_library(strata_spec STATIC
  src/spec/suffix_drafter.cpp
  src/spec/pack_bpe_codec.cpp
  src/spec/controller.cpp
  src/spec/draft_policy.cpp
  src/spec/draft_source.cpp
)
target_include_directories(strata_spec PUBLIC "${_eng}/include")

# ---------------------------------------------------------------------------
# 3. CPU expert pool & SIMD kernels (x86-64 AVX/AVX2/AVX-512, zero ggml)
# ---------------------------------------------------------------------------
include(CheckCXXSourceCompiles)
if(MSVC)
  set(CMAKE_REQUIRED_FLAGS "/arch:AVX2")
else()
  set(CMAKE_REQUIRED_FLAGS "-mavx2 -mfma -mf16c")
endif()
check_cxx_source_compiles([=[
#include <immintrin.h>
#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("avxvnni")))
#endif
static __m256i dots(__m256i a, __m256i b) { return _mm256_dpbusd_avx_epi32(_mm256_dpwssd_avx_epi32(a, a, b), a, b); }
int main() {
  volatile int x = 1;
  return _mm256_extract_epi32(dots(_mm256_set1_epi32(x), _mm256_set1_epi32(x)), 0) == 0;
}
]=] STRATA_HAVE_AVXVNNI_INTRINSICS)
unset(CMAKE_REQUIRED_FLAGS)
if(STRATA_HAVE_AVXVNNI_INTRINSICS)
  set(_strata_avxvnni STRATA_AVXVNNI=1)
else()
  set(_strata_avxvnni STRATA_AVXVNNI=0)
endif()

add_library(strata_kernels_cpu STATIC
  src/kernels/cpu/expert.cpp
  src/kernels/cpu/pool.cpp
  src/kernels/cpu/expert_layout.cpp
  src/kernels/cpu/q2_avx2.cpp
  src/kernels/cpu/hadamard.cpp
  src/kernels/cpu/native_expert.cpp
  src/kernels/cpu/iq_avx512.cpp
  src/kernels/cpu/iq_avx2.cpp
  src/kernels/cpu/kq_avx2.cpp
  src/kernels/cpu/kq_dots_avx2.cpp
  src/kernels/cpu/kq_avx512.cpp
  src/kernels/cpu/kq_avx1.cpp
  src/kernels/cpu/q2_avx1.cpp
  src/kernels/cpu/iq_avx1.cpp
  src/kernels/cpu/nvfp4_avx512.cpp
  src/kernels/cpu/nvfp4_avx2.cpp
  src/kernels/cpu/tq_cpu.cpp
  src/kernels/cpu/tq_avx2.cpp
  src/kernels/cpu/tq_avx512.cpp
)
target_include_directories(strata_kernels_cpu
  PUBLIC  "${_eng}/include"
  PRIVATE "${_eng}/third_party/ggml"
)
target_compile_definitions(strata_kernels_cpu PUBLIC STRATA_NATIVE_EXPERTS=1 STRATA_OWN_CPU_QUANT=1)
target_link_libraries(strata_kernels_cpu PUBLIC strata_quant Threads::Threads)

set_property(SOURCE src/kernels/cpu/q2_avx2.cpp APPEND PROPERTY COMPILE_DEFINITIONS ${_strata_avxvnni})
set_property(SOURCE src/kernels/cpu/iq_avx2.cpp APPEND PROPERTY COMPILE_DEFINITIONS ${_strata_avxvnni})

if(MSVC)
  set_source_files_properties(
    src/kernels/cpu/expert.cpp
    src/kernels/cpu/iq_avx512.cpp
    src/kernels/cpu/nvfp4_avx512.cpp
    src/kernels/cpu/kq_avx512.cpp
    src/kernels/cpu/tq_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX512"
  )
  set_source_files_properties(
    src/kernels/cpu/q2_avx2.cpp
    src/kernels/cpu/iq_avx2.cpp
    src/kernels/cpu/kq_avx2.cpp
    src/kernels/cpu/kq_dots_avx2.cpp
    src/kernels/cpu/nvfp4_avx2.cpp
    src/kernels/cpu/tq_avx2.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX2"
  )
  set_source_files_properties(
    src/kernels/cpu/kq_avx1.cpp
    src/kernels/cpu/q2_avx1.cpp
    src/kernels/cpu/iq_avx1.cpp
    PROPERTIES COMPILE_OPTIONS "/arch:AVX"
  )
else()
  set_source_files_properties(
    src/kernels/cpu/expert.cpp
    src/kernels/cpu/iq_avx512.cpp
    src/kernels/cpu/nvfp4_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx512vbmi;-mavx512vpopcntdq;-mbmi2;-mf16c;-mfma"
  )
  set_source_files_properties(
    src/kernels/cpu/kq_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512dq;-mavx512vnni;-mavx512vbmi;-mavx2;-mfma;-mf16c"
  )
  set_source_files_properties(
    src/kernels/cpu/tq_avx512.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx512f;-mavx512bw;-mavx512vl;-mavx512vnni;-mavx512vbmi;-mavx2;-mfma;-mf16c"
  )
  set_source_files_properties(
    src/kernels/cpu/q2_avx2.cpp
    src/kernels/cpu/iq_avx2.cpp
    src/kernels/cpu/kq_avx2.cpp
    src/kernels/cpu/kq_dots_avx2.cpp
    src/kernels/cpu/nvfp4_avx2.cpp
    src/kernels/cpu/tq_avx2.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c"
  )
  set_source_files_properties(
    src/kernels/cpu/kq_avx1.cpp
    PROPERTIES COMPILE_OPTIONS "-mavx"
  )
  set_source_files_properties(
    src/kernels/cpu/q2_avx1.cpp
    src/kernels/cpu/iq_avx1.cpp
    PROPERTIES COMPILE_OPTIONS "-msse4.2;-mavx;-mno-avx2;-mno-fma;-mno-f16c"
  )
endif()

# ---------------------------------------------------------------------------
# 4. CUDA sm_89 Qwen3.8-Flash-Next engine targets (strata)
# ---------------------------------------------------------------------------
if(STRATA_ENABLE_CUDA)
  add_library(strata_core STATIC
    src/core/device.cu
    src/core/pinned.cu
    src/platform/memory.cpp
    src/platform/io_priority.cpp
    src/core/graph.cpp
    src/core/weights.cpp
    src/core/layout.cpp
  )
  target_include_directories(strata_core PUBLIC "${_eng}/include")
  target_compile_definitions(strata_core PUBLIC STRATA_HAVE_DFLASH2=1)
  target_link_libraries(strata_core PUBLIC ${_strata_gpu_runtime_target} Threads::Threads ${CMAKE_DL_LIBS})

  # sm_89 stubs for Blackwell-only FP4 Tensor Core entry points
  add_library(strata_pf_fp4 STATIC
    src/prefill/moe_fp4_tc_absent.cpp
    src/prefill/dense_fp4_tc_absent.cpp
    src/prefill/moe_fp8_mxf_tc_absent.cpp
    src/kernels/cuda/nvfp4_decode_sm120_absent.cpp
  )
  target_include_directories(strata_pf_fp4
    PUBLIC  "${_eng}/include"
    PRIVATE "${_eng}/third_party/ggml"
  )
  target_link_libraries(strata_pf_fp4 PUBLIC strata_quant ${_strata_gpu_runtime_target})

  add_library(strata_kernels STATIC
    src/kernels/cuda/dequant_s2.cu
    src/kernels/cuda/s2_gemv.cu
    src/kernels/cuda/s_gemv.cu
    src/kernels/cuda/s_gemv_pair.cu
    src/kernels/cuda/s2_gemv_quads.cu
    src/kernels/cuda/s2_gemv_fast.cu
    src/kernels/cuda/router_top10.cu
    src/kernels/cuda/quantize_act.cu
    src/kernels/cuda/rope.cu
    src/kernels/cuda/sampler.cu
    src/kernels/cuda/s2_gemv_q8.cu
    src/kernels/cuda/s2_expert_grouped.cu
    src/kernels/cuda/shared_expert.cu
    src/kernels/cuda/gr.cu
    src/kernels/cuda/gdn.cu
    src/kernels/cuda/qsa.cu
    src/kernels/cuda/elementwise.cu
    src/kernels/cuda/bf16_gemv.cu
    src/kernels/cuda/native_mmvq.cu
    src/kernels/cuda/native_bf16.cu
    src/kernels/cuda/native_gr_norm.cu
    src/kernels/cuda/native_moe.cu
    src/kernels/cuda/native_gdn.cu
    src/kernels/cuda/native_gr_postops.cu
    src/kernels/cuda/native_router.cu
    src/kernels/cuda/route_prior.cu
    src/kernels/cuda/native_gdn_preprocess.cu
    src/kernels/cuda/native_qsa.cu
    src/kernels/cuda/native_rope.cu
    src/kernels/cuda/native_ple_postops.cu
    src/kernels/cuda/native_flash_attn.cu
    src/kernels/cuda/native_qsa_indexer.cu
    src/kernels/cuda/native_qsa_score.cu
    src/kernels/cuda/ple.cu
    src/kernels/cuda/kv_q8.cu
    src/kernels/cuda/kv_stream.cu
    src/kernels/cuda/kv_q4.cu
    src/kernels/cuda/fused_gr.cu
    src/kernels/cuda/cvec.cu
    src/kernels/cuda/qsa_decode_attn.cu
    src/kernels/cuda/qsa_prompt_attn.cu
    src/kernels/cuda/fused_gdn.cu
    src/kernels/cuda/dequant_bf16.cu
    src/kernels/cuda/qsa_select.cu
    src/kernels/cuda/qsa_pattn.cu
    src/kernels/cuda/verify_kernels.cu
    src/kernels/cuda/tree_verify_kernels.cu
    src/kernels/cuda/dflash2.cu
    src/kernels/cuda/iq_kernels.cu
    src/kernels/cuda/rdna_gr.cu
    src/kernels/cuda/rdna_mmvq.cu
    src/kernels/cuda/megakernel_gdn.cu
    src/kernels/cuda/vhead_bitplane.cu
    src/kernels/cuda/dense_i8_tc.cu
    src/kernels/cuda/r9700_suffix_sam.cu
    src/kernels/ngram.cpp
    src/ngram/ple_reader.cpp
    src/platform/direct_file.cpp
  )
  target_include_directories(strata_kernels
    PUBLIC  "${_eng}/include"
    PRIVATE "${_eng}/third_party/ggml"
  )
  target_compile_definitions(strata_kernels PUBLIC STRATA_MOE_PROVIDER=1)
  target_link_libraries(strata_kernels PUBLIC strata_core strata_pf_fp4)

  add_library(strata_engine STATIC
    src/core/layer.cpp
    src/core/session.cpp
    src/core/expert_source.cpp
    src/core/remote_experts.cpp
    src/core/remote_expert_opt.cu
    src/core/expert_cache.cpp
    src/core/native_head.cpp
    src/core/native_dense.cpp
    src/core/verify.cpp
    src/core/mtp.cpp
    src/core/dflash2.cpp
    src/core/conversation_snapshot.cpp
    src/core/conversation_state.cpp
    src/core/conversation_memory.cpp
    src/core/peer_experts.cpp
    src/core/arch_defaults.cpp
    src/core/nv_defaults.cpp
    src/core/vmm.cpp
    src/core/conversation_file.cpp
    src/core/shared_kv_pool.cpp
    src/core/cpu_moe_pool.cpp
  )
  target_include_directories(strata_engine PUBLIC "${_eng}/include")
  target_link_libraries(strata_engine PUBLIC strata_core strata_kernels strata_kernels_cpu ${_strata_gpu_runtime_target})

  add_library(strata_pf_own STATIC
    src/prefill/moe_fused.cu
    src/prefill/moe_fused_iq.cu
    src/prefill/moe_helpers.cu
    src/prefill/moe_fused_iq_q36.cu
    src/prefill/mmq_absent.cpp
  )
  target_include_directories(strata_pf_own
    PUBLIC  "${_eng}/include"
    PRIVATE "${_eng}/third_party/ggml"
  )
  target_compile_options(strata_pf_own PRIVATE
    $<$<COMPILE_LANGUAGE:CUDA>:--extended-lambda -use_fast_math>
    $<$<AND:$<COMPILE_LANGUAGE:CUDA>,$<CXX_COMPILER_ID:MSVC>>:-Xcompiler=/bigobj>
  )
  target_link_libraries(strata_pf_own PUBLIC strata_pf_fp4 strata_quant ${_strata_gpu_runtime_target})
  if(TARGET CUDA::cuda_driver)
    target_link_libraries(strata_pf_own PUBLIC CUDA::cuda_driver)
  endif()

  add_library(strata_prefill STATIC
    src/prefill/gemm.cu
    src/prefill/kernels.cu
    src/prefill/prefill.cpp
    src/prefill/gdn_chunk.cu
  )
  target_include_directories(strata_prefill PUBLIC "${_eng}/include" ${_strata_gpu_include_directories})
  target_compile_definitions(strata_prefill PUBLIC STRATA_PREFILL_FUSED=1)
  target_link_libraries(strata_prefill PUBLIC strata_engine strata_pf_own ${_strata_gpu_blas_target} ${_strata_gpu_runtime_target})

  add_executable(strata src/program/generate.cpp)
  target_include_directories(strata PRIVATE "${_eng}/include" ${_strata_gpu_include_directories})
  target_link_libraries(strata PRIVATE strata_engine strata_prefill strata_spec ${_strata_gpu_runtime_target})
  if(MSVC)
    target_sources(strata PRIVATE "${_eng}/cmake/strata-utf8.manifest")
    target_link_options(strata PRIVATE "LINKER:/STACK:8388608")
    target_compile_options(strata PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/bigobj>)
  endif()
  set_target_properties(strata PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()

# ---------------------------------------------------------------------------
# 5. Host CPU unit tests (zero ggml, zero GPU required)
# ---------------------------------------------------------------------------
if(STRATA_BUILD_TESTS)
  enable_testing()

  if(TARGET strata)
    add_test(NAME lite_serve_cli
      COMMAND "${CMAKE_COMMAND}" "-DENGINE=$<TARGET_FILE:strata>"
              -P "${_eng}/tests/program/lite_serve_cli.cmake")
  endif()

  add_executable(lite_draft_test tests/program/lite_draft_test.cpp)
  target_link_libraries(lite_draft_test PRIVATE strata_spec)
  add_test(NAME lite_draft_test COMMAND lite_draft_test)

  add_executable(request_options_test tests/program/request_options_test.cpp)
  target_include_directories(request_options_test PRIVATE "${_eng}/include")
  add_test(NAME request_options_test COMMAND request_options_test)

  add_executable(lite_decode_test tests/program/lite_decode_test.cpp)
  target_include_directories(lite_decode_test PRIVATE "${_eng}/include")
  add_test(NAME lite_decode_test COMMAND lite_decode_test)

  add_executable(lite_cache_test tests/program/lite_cache_test.cpp)
  target_include_directories(lite_cache_test PRIVATE "${_eng}/include")
  add_test(NAME lite_cache_test COMMAND lite_cache_test)

  add_executable(quant_selftest tests/quant/quant_selftest.cpp)
  target_link_libraries(quant_selftest PRIVATE strata_quant)
  add_test(NAME quant_selftest COMMAND quant_selftest)

  add_executable(sk_tier_test tests/quant/sk_tier_test.cpp)
  target_include_directories(sk_tier_test PRIVATE "${_eng}/src/quant")
  target_link_libraries(sk_tier_test PRIVATE strata_quant)
  add_test(NAME sk_tier_test COMMAND sk_tier_test)

  add_executable(nvfp4_decode_model_test tests/quant/nvfp4_decode_model_test.cpp)
  target_link_libraries(nvfp4_decode_model_test PRIVATE strata_quant)
  add_test(NAME nvfp4_decode_model_test COMMAND nvfp4_decode_model_test)

  add_executable(suffix_drafter_test src/spec/suffix_drafter_test.cpp)
  target_link_libraries(suffix_drafter_test PRIVATE strata_spec)
  add_test(NAME suffix_drafter_test COMMAND suffix_drafter_test)

  add_executable(controller_test src/spec/controller_test.cpp)
  target_link_libraries(controller_test PRIVATE strata_spec)
  add_test(NAME controller_test COMMAND controller_test)

  add_executable(draft_policy_test src/spec/draft_policy_test.cpp)
  target_link_libraries(draft_policy_test PRIVATE strata_spec)
  if(MSVC)
    target_link_options(draft_policy_test PRIVATE "/STACK:8388608")
  endif()
  add_test(NAME draft_policy_test COMMAND draft_policy_test)

  add_executable(cpu_moe_pool_test src/core/cpu_moe_pool_test.cpp src/core/cpu_moe_pool.cpp)
  target_include_directories(cpu_moe_pool_test PRIVATE "${_eng}/include")
  add_test(NAME cpu_moe_pool_test COMMAND cpu_moe_pool_test)

  add_executable(memory_guard_test tests/core/memory_guard_test.cpp src/core/conversation_memory.cpp)
  target_include_directories(memory_guard_test PRIVATE "${_eng}/include")
  add_test(NAME memory_guard_test COMMAND memory_guard_test)

  add_executable(window_limits_test src/core/window_limits_test.cpp)
  target_include_directories(window_limits_test PRIVATE "${_eng}/include")
  add_test(NAME window_limits_test COMMAND window_limits_test)

  add_executable(conv_cache_test src/program/conv_cache_test.cpp)
  target_include_directories(conv_cache_test PRIVATE "${_eng}/include")
  add_test(NAME conv_cache_test COMMAND conv_cache_test)

  foreach(_t quant_selftest sk_tier_test nvfp4_decode_model_test suffix_drafter_test controller_test
             draft_policy_test cpu_moe_pool_test memory_guard_test window_limits_test conv_cache_test)
    set_target_properties(${_t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  endforeach()
endif()
