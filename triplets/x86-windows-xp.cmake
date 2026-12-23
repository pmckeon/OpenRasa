# vcpkg triplet for OpenRasa's XP build (preset release-xp): 32-bit, every library static, the static C runtime, built with MSVC v141 (14.16,
# the last toolset with XP support; Visual Studio Installer: "MSVC v141 - VS 2017 C++ x64/x86 build tools (v14.16)").
#
# The Windows SDK: the libraries are static, so they take only headers from it; the C runtime itself (libucrt.lib) is linked into OpenRasa.exe,
# which must be linked against the Windows 10 SDK 10.0.17763 - its static UCRT still loads the Vista functions (FlsAlloc,
# InitializeCriticalSectionEx) dynamically with XP fallbacks, where the Windows 11 SDKs' libucrt.lib imports them and XP cannot start the exe.
# Configure and build OpenRasa from "vcvarsall.bat amd64_x86 10.0.17763.0 -vcvars_ver=14.16" (build.cmd xp).
#
# OpenRasa is GPL-3, so the LGPL libraries (mpg123) may be linked statically too - the Linux triplet keeps them shared for its package.
set(VCPKG_TARGET_ARCHITECTURE x86)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_PLATFORM_TOOLSET v141)
set(VCPKG_PLATFORM_TOOLSET_VERSION 14.16)

# Windows XP's headers: no Vista+ declarations, so nothing calls them by accident (what still does is loaded with GetProcAddress).
set(VCPKG_C_FLAGS "/D_WIN32_WINNT=0x0501 /DWINVER=0x0501")
set(VCPKG_CXX_FLAGS "/D_WIN32_WINNT=0x0501 /DWINVER=0x0501")
