# Trimmed cleanroom CMakeLists.txt for strata-vision (Qwen3.8-Flash-Next vision tower)
# Zero ggml, zero llama.cpp, zero mtmd. Supports x86-64 SSE4.1/AVX/AVX2/AVX-512 and optional CUDA sm_89.

cmake_minimum_required(VERSION 3.21)
project(strata_vision C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(STRATA_VISION_CUDA "Build GPU vision tower (vit_gpu.cu with cuBLAS, sm_89)" OFF)
option(STRATA_VISION_TESTS "Build cleanroom vision CPU unit tests" OFF)

if(MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

if(STRATA_VISION_CUDA)
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES OR CMAKE_CUDA_ARCHITECTURES STREQUAL "")
    set(CMAKE_CUDA_ARCHITECTURES "89" CACHE STRING "CUDA architecture (RTX 4090D = sm_89)" FORCE)
  endif()
  if(MSVC AND NOT DEFINED CMAKE_CUDA_RUNTIME_LIBRARY)
    set(CMAKE_CUDA_RUNTIME_LIBRARY Shared)
  endif()
  enable_language(CUDA)
  set(CMAKE_CUDA_STANDARD 17)
  set(CMAKE_CUDA_STANDARD_REQUIRED ON)
  find_package(CUDAToolkit REQUIRED)
  if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/utf-8>)
  endif()
endif()

find_package(Threads REQUIRED)
set(_own "${CMAKE_CURRENT_SOURCE_DIR}/own")
set(_stb "${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/third_party/stb")

add_library(strata_vit_own STATIC
  "${_own}/gguf_lite.cpp"
  "${_own}/vit_geometry.cpp"
  "${_own}/image_prep.cpp"
  "${_own}/image_resize.cpp"
  "${_own}/vit_ref.cpp"
  "${_own}/own_reader.cpp"
  "${_own}/vit_cpu.cpp"
  "${_own}/cpu_ops.cpp"
  "${_own}/cpu_kernels_scalar.cpp"
  "${_own}/cpu_kernels_sse41.cpp"
  "${_own}/cpu_kernels_avx.cpp"
  "${_own}/cpu_kernels_avx2.cpp"
  "${_own}/cpu_kernels_avx512.cpp"
  "${_own}/cpu_kernels_neon.cpp"
)
target_include_directories(strata_vit_own PUBLIC "${_own}" PRIVATE "${_stb}")
target_link_libraries(strata_vit_own PUBLIC Threads::Threads)

if(MSVC)
  set_source_files_properties("${_own}/image_resize.cpp" PROPERTIES COMPILE_OPTIONS "/fp:precise")
  set_source_files_properties("${_own}/cpu_kernels_avx.cpp" PROPERTIES COMPILE_OPTIONS "/arch:AVX")
  set_source_files_properties("${_own}/cpu_kernels_avx2.cpp" PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
  set_source_files_properties("${_own}/cpu_kernels_avx512.cpp" PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
else()
  set_source_files_properties("${_own}/image_resize.cpp" PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
  set_source_files_properties(
    "${_own}/vit_ref.cpp"
    "${_own}/vit_cpu.cpp"
    "${_own}/cpu_kernels_scalar.cpp"
    "${_own}/cpu_kernels_neon.cpp"
    PROPERTIES COMPILE_OPTIONS "-O3"
  )
  set_source_files_properties("${_own}/cpu_kernels_sse41.cpp" PROPERTIES COMPILE_OPTIONS "-O3;-msse4.1")
  set_source_files_properties("${_own}/cpu_kernels_avx.cpp" PROPERTIES COMPILE_OPTIONS "-O3;-mavx")
  set_source_files_properties("${_own}/cpu_kernels_avx2.cpp" PROPERTIES COMPILE_OPTIONS "-O3;-mavx2;-mfma;-mf16c")
  set_source_files_properties(
    "${_own}/cpu_kernels_avx512.cpp"
    PROPERTIES COMPILE_OPTIONS "-O3;-mavx2;-mfma;-mf16c;-mavx512f;-mavx512bw;-mavx512dq;-mavx512vl"
  )
endif()

if(STRATA_VISION_CUDA)
  target_sources(strata_vit_own PRIVATE "${_own}/vit_gpu.cu")
  target_compile_definitions(strata_vit_own PUBLIC STRATA_VIT_GPU STRATA_VIT_CUDA)
  target_link_libraries(strata_vit_own PUBLIC CUDA::cublas CUDA::cudart)
  set_target_properties(strata_vit_own PROPERTIES CUDA_SEPARABLE_COMPILATION OFF)
endif()

add_executable(strata-vision strata_vision.cpp)
target_link_libraries(strata-vision PRIVATE strata_vit_own)
if(MSVC)
  target_sources(strata-vision PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/strata-utf8.manifest")
endif()
if(UNIX AND NOT APPLE)
  set_target_properties(strata-vision PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
  target_link_options(strata-vision PRIVATE -Wl,--enable-new-dtags)
endif()
set_target_properties(strata-vision PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(STRATA_VISION_TESTS)
  enable_testing()

  add_executable(strata-vision-own-test "${_own}/test_gguf_geometry.cpp")
  target_link_libraries(strata-vision-own-test PRIVATE strata_vit_own)
  set_target_properties(strata-vision-own-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME vision_gguf_geometry COMMAND strata-vision-own-test)

  add_executable(strata-vision-own-cpu-test "${_own}/test_cpu_kernels.cpp")
  target_link_libraries(strata-vision-own-cpu-test PRIVATE strata_vit_own)
  set_target_properties(strata-vision-own-cpu-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME vision_cpu_kernels COMMAND strata-vision-own-cpu-test)

  add_executable(strata-vision-own-prep-check "${_own}/test_image_prep.cpp")
  target_link_libraries(strata-vision-own-prep-check PRIVATE strata_vit_own)
  set_target_properties(strata-vision-own-prep-check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME vision_image_prep COMMAND strata-vision-own-prep-check)
endif()
