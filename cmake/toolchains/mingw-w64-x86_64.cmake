# cmake/toolchains/mingw-w64-x86_64.cmake
#
# Cross-compile toolchain for building deskflow for Windows x86_64
# from Linux using mingw-w64. Used by scripts/build-windows.sh.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(MINGW_BIN "/usr/bin" CACHE PATH "mingw-w64 toolchain bin directory")

set(CMAKE_C_COMPILER   "${MINGW_BIN}/x86_64-w64-mingw32-gcc")
set(CMAKE_CXX_COMPILER "${MINGW_BIN}/x86_64-w64-mingw32-g++")
set(CMAKE_RC_COMPILER  "${MINGW_BIN}/x86_64-w64-mingw32-windres")
set(CMAKE_AR            "${MINGW_BIN}/x86_64-w64-mingw32-ar" CACHE FILEPATH "ar")
set(CMAKE_RANLIB        "${MINGW_BIN}/x86_64-w64-mingw32-ranlib" CACHE FILEPATH "ranlib")
set(CMAKE_STRIP         "${MINGW_BIN}/x86_64-w64-mingw32-strip" CACHE FILEPATH "strip")

list(APPEND CMAKE_FIND_ROOT_PATH "/usr/x86_64-w64-mingw32")

# Add a shim directory with case-mismatch fixups (Windows.h -> windows.h)
# so source code written for MSVC/clang-cl (#include <Windows.h>) finds
# mingw's lowercase header.
if(DEFINED ENV{DESKFLOW_WINDOWS_SHIM} AND EXISTS "$ENV{DESKFLOW_WINDOWS_SHIM}")
  list(APPEND CMAKE_FIND_ROOT_PATH "$ENV{DESKFLOW_WINDOWS_SHIM}")
endif()

# Allow extra Windows search prefixes passed via CMAKE_PREFIX_PATH (Qt 6,
# OpenSSL) to also be probed -- they live on the host filesystem but
# contain Windows binaries.
if(CMAKE_PREFIX_PATH)
  list(APPEND CMAKE_FIND_ROOT_PATH ${CMAKE_PREFIX_PATH})
endif()

# Make find_package() look only inside the cross sysroot, not on the host.
# We allow PROGRAM (e.g. windeployqt) to be found on the host so a
# stub script can satisfy the find_program() call -- the actual deploy
# step is irrelevant during cross-compile.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Static-lib link order: deskflow's internal static libs have cycles
# (app <-> client <-> platform) that MSVC tolerates but GNU ld does not.
# Wrap the whole link in a rescan group so order does not matter. Note:
# APPEND to CMAKE_CXX_STANDARD_LIBRARIES_INIT, do not replace it -- the
# init value carries mingw's default system import libs (kernel32,
# gdi32, user32, ...).
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--start-group")
string(APPEND CMAKE_CXX_STANDARD_LIBRARIES_INIT " -Wl,--end-group")

# mingw runtime: link libgcc/libstdc++ statically so the bundle needs
# fewer DLLs. Also add the Windows.h -> windows.h shim include path for
# case-mismatch (passed via env from scripts/build-windows.sh).
set(_EXTRA_INCLUDES "")
if(DEFINED ENV{DESKFLOW_WINDOWS_SHIM} AND EXISTS "$ENV{DESKFLOW_WINDOWS_SHIM}")
  set(_EXTRA_INCLUDES "-I$ENV{DESKFLOW_WINDOWS_SHIM}")
endif()
set(CMAKE_CXX_FLAGS_INIT "-static-libgcc -static-libstdc++ -Wl,-Bstatic -lstdc++ -lpthread -fext-numeric-literals ${_EXTRA_INCLUDES}")
set(CMAKE_C_FLAGS_INIT   "-static-libgcc -fext-numeric-literals ${_EXTRA_INCLUDES}")

# Constants.h.in references @REQUIRED_MSVC_RUNTIME_{MAJOR,MINOR}@ for the
# Windows installer metadata. Cross-compiling from Linux cannot resolve
# the actual MSVC runtime version; provide sensible defaults so the
# generated header stays syntactically valid.
set(REQUIRED_MSVC_RUNTIME_MAJOR "0" CACHE STRING "MSVC runtime major (default for cross-compile)" FORCE)
set(REQUIRED_MSVC_RUNTIME_MINOR "0" CACHE STRING "MSVC runtime minor (default for cross-compile)" FORCE)
