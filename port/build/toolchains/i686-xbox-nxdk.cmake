# The original Xbox (port/xbox): 32-bit x86 with the MS ABI, Pentium III (SSE1, x87 for doubles), linked over nxdk
# by port/xbox/build/link-xbox.sh into an XBE. Built inside localhost/halo3-xbox-build (port/xbox/container).
#
#   cmake -S port/build -B build-xbox -G Ninja --toolchain port/build/toolchains/i686-xbox-nxdk.cmake \
#     -DHALO3_RETAIL_PE=/retail/default.pe
#   ninja -C build-xbox halo3_game
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET i686-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET i686-pc-windows-msvc)
set(CMAKE_LINKER lld-link)
set(HALO3_PORT_TARGET xbox)
# Compiler checks would try to link before the port has a runtime.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
