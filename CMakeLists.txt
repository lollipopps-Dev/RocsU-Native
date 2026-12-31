cmake_minimum_required(VERSION 3.22)
project(rocsu LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
option(ROCSU_SANITIZE "Find memory mistakes while testing" OFF)
if(ROCSU_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(rocsu_third_party STATIC third_party/xbyak_aarch64/src/xbyak_aarch64_impl.cpp third_party/puff/puff.c)
target_include_directories(rocsu_third_party SYSTEM PUBLIC third_party/xbyak_aarch64 third_party/xbyak_aarch64/xbyak_aarch64)
target_compile_options(rocsu_third_party PRIVATE -w -fno-sanitize=all)

add_library(rocsu STATIC
  core/selftest.cpp core/loader/report.cpp core/loader/rpx.cpp core/loader/wua.cpp core/loader/zstd.cpp core/ppc/decode.cpp core/ppc/estimate.cpp core/ppc/interpreter.cpp core/os/system.cpp
  core/os/threads.cpp core/os/locks.cpp core/os/memory.cpp core/os/files.cpp core/os/filesystem.cpp core/os/text.cpp core/os/runtime.cpp core/os/libraries.cpp core/os/gx2.cpp core/os/sound.cpp runtime/gfx/gpu.cpp runtime/gfx/relay.cpp runtime/gfx/tiling.cpp runtime/gfx/texture.cpp runtime/gfx/shader.cpp runtime/gfx/notes.cpp runtime/gfx/vulkan.cpp runtime/commands.cpp
  core/translator/translate.cpp core/translator/savefile.cpp core/translator/sha256.cpp core/translator/run.cpp)
target_link_libraries(rocsu PUBLIC rocsu_third_party ${CMAKE_DL_LIBS})
target_compile_options(rocsu PRIVATE -Wall -Wextra)
# The interpreter changes the rounding mode, and must not merge a multiply and an add by itself.
set_source_files_properties(core/ppc/interpreter.cpp PROPERTIES COMPILE_OPTIONS "-frounding-math;-ffp-contract=off")
# What RocsU remembers about a game's shaders is only right for the same translation. So its version is a fingerprint of these files.
set(pictures "")
foreach(f shader.h shader.cpp shader_ops.def spirv.h registers.h gpu.h gpu.cpp texture.h texture.cpp vulkan.cpp notes.h)
  file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gfx/${f}" one)
  string(APPEND pictures "${one}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "runtime/gfx/${f}")
endforeach()
string(SHA256 pictures "${pictures}")
set_source_files_properties(runtime/gfx/notes.cpp PROPERTIES COMPILE_DEFINITIONS "ROCSU_PICTURES_VERSION=\"${pictures}\"")
# Vulkan's structures are meant to be filled in part: the rest is zero.
set_source_files_properties(runtime/gfx/vulkan.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")

if(ANDROID)
  # The same test programs as on Linux. Android only installs files called lib*.so, so they get such names.
  foreach(t test_ppc test_qemu test_loader test_savefile test_translator test_shader test_texture)
    add_executable(${t} tests/${t}.cpp)
  endforeach()
  add_executable(rocsu-cli tools/rocsu.cpp)
  foreach(t test_ppc test_qemu test_loader test_savefile test_translator test_shader test_texture rocsu-cli)
    target_link_libraries(${t} rocsu)
    set_target_properties(${t} PROPERTIES PREFIX lib SUFFIX .so)
    if(CMAKE_LIBRARY_OUTPUT_DIRECTORY)
      set_target_properties(${t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
    endif()
  endforeach()
  return()
endif()

add_executable(rocsu-cli tools/rocsu.cpp)
target_link_libraries(rocsu-cli rocsu)

enable_testing()
include(tests/tests.cmake)
