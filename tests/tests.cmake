# Every test runs on the PC and, under QEMU, as ARM64.
set(ROOT ${CMAKE_SOURCE_DIR})
set(HB ${CMAKE_BINARY_DIR}/homebrew)
if(CMAKE_CROSSCOMPILING)
  set(ARM64 ON)
  set(EMU qemu-aarch64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  set(ARM64 ON)
endif()

function(rocsu_test name)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} rocsu)
  target_compile_options(${name} PRIVATE -Wall)
endfunction()
foreach(t test_ppc test_qemu test_loader test_savefile)
  rocsu_test(${t})
endforeach()

add_custom_command(OUTPUT ${HB}/hello.rpx ${HB}/hello.readrpl ${HB}/hello.expected
  COMMAND ${ROOT}/scripts/build_homebrew.sh ${HB}
  DEPENDS tests/homebrew/hello.c tests/homebrew/cancel.S tests/homebrew/imports.s tests/homebrew/rpx.ld scripts/build_homebrew.sh)
add_custom_command(OUTPUT ${HB}/ppc_runner
  COMMAND ${CMAKE_COMMAND} -E make_directory ${HB}
  COMMAND powerpc-linux-gnu-gcc -O1 -static -no-pie -mcpu=750 -mno-altivec -Wl,--no-warnings ${ROOT}/tests/ppc_runner.c -o ${HB}/ppc_runner
  DEPENDS tests/ppc_runner.c)
add_custom_target(homebrew ALL DEPENDS ${HB}/hello.rpx ${HB}/ppc_runner)

add_test(NAME ppc_rules COMMAND test_ppc)
add_test(NAME ppc_against_qemu COMMAND ${ROOT}/tests/run_qemu_compare.sh ${HB}/ppc_runner 1000 ${EMU} $<TARGET_FILE:test_qemu>)
add_test(NAME ppc_fingerprints COMMAND ${ROOT}/tests/run_qemu_digest.sh ${HB}/ppc_runner 1000 ${EMU} $<TARGET_FILE:test_qemu>)
add_test(NAME rpx_damaged COMMAND test_loader ${HB}/hello.rpx)
add_test(NAME rpx_against_readrpl COMMAND ${ROOT}/tests/run_homebrew.sh readrpl ${HB} ${EMU} $<TARGET_FILE:rocsu-cli>)
add_test(NAME savefile COMMAND test_savefile)
add_test(NAME cancel COMMAND ${ROOT}/tests/run_homebrew.sh cancel ${HB} ${EMU} $<TARGET_FILE:rocsu-cli>)
add_test(NAME homebrew_interpreter COMMAND ${ROOT}/tests/run_homebrew.sh slow ${HB} ${EMU} $<TARGET_FILE:rocsu-cli>)
if(ARM64)
  rocsu_test(test_translator)
  rocsu_test(test_selftest)
  add_test(NAME app_self_test COMMAND test_selftest)
  foreach(part 0 1 2 3)
    add_test(NAME translator_each_instruction_${part} COMMAND test_translator singles ${part} 4)
  endforeach()
  add_test(NAME translator_fast_path COMMAND test_translator fast)
  add_test(NAME translator_random_programs COMMAND test_translator programs)
  add_test(NAME homebrew_translated COMMAND ${ROOT}/tests/run_homebrew.sh play ${HB} ${EMU} $<TARGET_FILE:rocsu-cli>)
else()
  add_test(NAME forbidden_files COMMAND ${ROOT}/tests/test_forbidden.sh)
endif()
