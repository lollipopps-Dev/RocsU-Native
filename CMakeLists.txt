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

add_library(rocsu_third_party STATIC third_party/xbyak_aarch64/src/xbyak_aarch64_impl.cpp third_party/puff/puff.c
  third_party/zlib/adler32.c third_party/zlib/compress.c third_party/zlib/crc32.c third_party/zlib/deflate.c third_party/zlib/inffast.c third_party/zlib/inflate.c third_party/zlib/inftrees.c third_party/zlib/trees.c third_party/zlib/uncompr.c third_party/zlib/zutil.c)
# Other names for zlib's functions, so that they never meet a zlib of the system.
set_source_files_properties(core/os/zip.cpp PROPERTIES COMPILE_DEFINITIONS Z_PREFIX)
target_include_directories(rocsu_third_party SYSTEM PUBLIC third_party/xbyak_aarch64 third_party/xbyak_aarch64/xbyak_aarch64)
target_compile_options(rocsu_third_party PRIVATE -w -fno-sanitize=all)
target_compile_definitions(rocsu_third_party PRIVATE Z_PREFIX)

add_library(rocsu STATIC
  core/selftest.cpp core/loader/report.cpp core/loader/rpx.cpp core/loader/wua.cpp core/loader/zstd.cpp core/ppc/decode.cpp core/ppc/estimate.cpp core/ppc/interpreter.cpp core/os/system.cpp
  core/os/threads.cpp core/os/locks.cpp core/os/memory.cpp core/os/files.cpp core/os/filesystem.cpp core/os/text.cpp core/os/runtime.cpp core/os/libraries.cpp core/os/offline.cpp core/os/zip.cpp core/os/keyboard.cpp core/os/gx2.cpp core/os/sound.cpp runtime/gfx/gpu.cpp runtime/gfx/relay.cpp runtime/gfx/tiling.cpp runtime/gfx/texture.cpp runtime/gfx/shader.cpp runtime/gfx/shader_read.cpp runtime/gfx/evaluate.cpp runtime/gfx/notes.cpp runtime/gfx/vulkan.cpp runtime/commands.cpp
  core/translator/translate.cpp core/translator/savefile.cpp core/translator/sha256.cpp core/translator/run.cpp)
target_link_libraries(rocsu PUBLIC rocsu_third_party ${CMAKE_DL_LIBS})
target_compile_options(rocsu PRIVATE -Wall -Wextra)
# Our font, for programs that ask for the console's (runtime.cpp).
set(FONT_FILE ${CMAKE_CURRENT_SOURCE_DIR}/android/app/src/main/res/font/rocsu_cut_regular.ttf)
file(READ ${FONT_FILE} font HEX)
string(REGEX REPLACE "(..)" "0x\\1," font "${font}")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/font.inc CONTENT "${font}\n" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FONT_FILE})
target_include_directories(rocsu PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# The interpreter changes the rounding mode, and must not merge a multiply and an add by itself.
set_source_files_properties(core/ppc/interpreter.cpp PROPERTIES COMPILE_OPTIONS "-frounding-math;-ffp-contract=off")
# What RocsU remembers about a game's shaders is only right for the same translation. So its version is a fingerprint of these files. Of the larger ones only the
# part between two marks, or nearly every update would throw away what the user's device has prepared.
set(pictures "")
foreach(f shader.h shader.cpp shader_read.h shader_read.cpp shader_ops.def spirv.h registers.h texture.h notes.h gpu.h vulkan.cpp)
  file(READ runtime/gfx/${f} part)
  if(f MATCHES "gpu.h|vulkan.cpp")
    string(FIND "${part}" "REMEMBERED" from)
    string(FIND "${part}" "REMEMBERED" to REVERSE)
    if(from EQUAL -1 OR from EQUAL to)
      message(FATAL_ERROR "${f} does not say which part is remembered")
    endif()
    math(EXPR length "${to} - ${from}")
    string(SUBSTRING "${part}" ${from} ${length} part)
  endif()
  string(SHA256 one "${part}")
  string(APPEND pictures "${one}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "runtime/gfx/${f}")
endforeach()
string(SHA256 pictures "${pictures}")
# 0.0.15-b counted in another way. As long as nothing has changed, its notes are still right.
# The same for 0.0.15-e, which gave a loaded texture a fingerprint for the log; nothing of that is kept. And for 0.0.15-d, which only moved the code that reads shaders to a file of its own: 30,000 random programs gave the same translations as before.
if(pictures STREQUAL 29a3e30d96131e60d7b276d319f48a2aece7321c38a68f8daf87d631d276e845 OR pictures STREQUAL 0c5c776710f308309eff37f5c5d0b12db3c780433fcf197c806dce9f18d97e2d OR pictures STREQUAL 0318d05b12854fe4c4646925fff6ff1caceb2c624c6a34db5ed89c6548f3a3f6)
  set(pictures 216b2767363d4a1e740d3540e64b2d103f2b9bac868c851934540d2db192a913)
endif()
message(STATUS "Remembered pictures: ${pictures}")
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
