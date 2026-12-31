# libadrenotools, and linkernsbypass

By Billy Laws. BSD-2-Clause (`LICENSE`, `lib/linkernsbypass/LICENSE`).
From https://github.com/bylaws/libadrenotools (commit 8fae8ce254dfc1344527e05301e43f37dea2df80) and https://github.com/bylaws/liblinkernsbypass (commit aa3975893d83ef1bc84c321ec60c65fbf1287887).

They make Android's Vulkan use a graphics driver from the app's own folder, not the one of the device.

What we changed: only the part that opens a driver is here. The parts that send files elsewhere, share memory with the chip, or set its speed are left out, and with them
`kgsl.h`, which has another license. `CMakeLists.txt` is ours. The files in `lib/linkernsbypass/` are not changed.
