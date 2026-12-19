# Cross-compile Spruce for Windows from a Linux host with mingw-w64.
#
#   cmake -S spruce -B build-win -DCMAKE_TOOLCHAIN_FILE=tools/mingw-w64-toolchain.cmake \
#         -DVulkan_INCLUDE_DIR=/path/to/vulkan-headers \
#         -DVulkan_LIBRARY=/path/to/libvulkan-1.dll.a
#
# The import library is generated from tools/vulkan-1.def with:
#   x86_64-w64-mingw32-dlltool -d tools/vulkan-1.def -l libvulkan-1.dll.a -D vulkan-1.dll
# (On Windows itself, MSVC can build one with: lib /def:vulkan-1.def /machine:x64 /out:vulkan-1.lib)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
# Statically link the mingw runtime so the exe depends only on system DLLs
# plus vulkan-1.dll (which GPU drivers ship as part of their Vulkan runtime).
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
