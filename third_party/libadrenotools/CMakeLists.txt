# Loads a graphics driver that the user picked. See README.md. Only for Android on ARM64.
add_library(linkernsbypass STATIC lib/linkernsbypass/android_linker_ns.cpp lib/linkernsbypass/elf_soname_patcher.cpp)
target_include_directories(linkernsbypass PUBLIC lib/linkernsbypass)
target_link_libraries(linkernsbypass android dl)

# A library of its own, which the app opens only when the user has chosen a driver: linkernsbypass does its work as soon as it is loaded.
add_library(adrenotools SHARED src/driver.cpp)
target_include_directories(adrenotools PUBLIC include PRIVATE src)
target_link_libraries(adrenotools android log linkernsbypass)

# These two are loaded by name, into a place of their own beside Android's Vulkan.
add_library(hook_impl SHARED src/hook/hook_impl.cpp)
target_include_directories(hook_impl PRIVATE include)
target_link_libraries(hook_impl linkernsbypass log)
add_library(main_hook SHARED src/hook/main_hook.c)
target_link_options(main_hook PRIVATE -z global)
target_link_libraries(main_hook hook_impl)
set_target_properties(adrenotools linkernsbypass PROPERTIES CXX_STANDARD 20)
set_target_properties(hook_impl main_hook PROPERTIES CXX_STANDARD 20 C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
