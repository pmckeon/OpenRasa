cmake_minimum_required(VERSION 3.21)

# Linux: static vcpkg libraries (triplets/x64-linux-openrasa.cmake). Set before project(), where vcpkg's toolchain reads it;
# a VCPKG_TARGET_TRIPLET given on the command line wins.
if (CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT DEFINED VCPKG_TARGET_TRIPLET)
    set(VCPKG_TARGET_TRIPLET "x64-linux-openrasa" CACHE STRING "vcpkg triplet")
    set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_SOURCE_DIR}/triplets" CACHE STRING "vcpkg triplet overlays")
endif()

project(OpenRasa VERSION 2.1.1 LANGUAGES C CXX)

# C++20 by default; the XP build's toolchain stops at C++17 (OPENRASA_CXX_STANDARD=17), which the code keeps to.
set(OPENRASA_CXX_STANDARD 20 CACHE STRING "C++ standard (17 for the XP toolchain)")
set(CMAKE_CXX_STANDARD ${OPENRASA_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The XP build (preset release-xp, triplet x86-windows-xp - see the triplet for the toolchain): the static C runtime as the libraries use, XP's
# Windows headers, and the image marked for Windows 5.01 (XP) - newer subsystem versions make XP refuse to start it.
if (VCPKG_TARGET_TRIPLET STREQUAL "x86-windows-xp")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
    add_compile_definitions(_WIN32_WINNT=0x0501 WINVER=0x0501)
    set(OPENRASA_XP ON)
endif()

# The renderer backend: vulkan (the default; Windows 8+ - the MSVC STL imports CreateFile2 / CopyFile2 -, Linux, macOS) or d3d9 (32-bit Windows, the XP build: Direct3D 9 running the game's
# own effects - no feature newer than the original client's). Only one is compiled in; the engine sees trrender's Renderer.h and Gpu.h
# either way.
set(OPENRASA_RENDERER "vulkan" CACHE STRING "Renderer backend: vulkan or d3d9")
set_property(CACHE OPENRASA_RENDERER PROPERTY STRINGS vulkan d3d9)
if (NOT OPENRASA_RENDERER STREQUAL "vulkan" AND NOT OPENRASA_RENDERER STREQUAL "d3d9")
    message(FATAL_ERROR "OPENRASA_RENDERER must be vulkan or d3d9, not '${OPENRASA_RENDERER}'")
endif()
if (OPENRASA_RENDERER STREQUAL "d3d9" AND NOT WIN32)
    message(FATAL_ERROR "the d3d9 renderer is Windows only")
endif()

find_package(SDL3 CONFIG REQUIRED)
if (OPENRASA_RENDERER STREQUAL "vulkan")
    set(OPENRASA_RENDERER_SOURCES        # the gpu:: layer and the scene renderer are trrender's (below); OpenRasa's own passes:
        src/render/UiGpuVulkan.cpp src/render/GammaPassVulkan.cpp src/render/AntiAliasPassVulkan.cpp src/render/ScreenFilterPassVulkan.cpp
        src/render/UiShaders.h)
    set(OPENRASA_RENDERER_LIBRARIES "")
else()
    set(OPENRASA_RENDERER_SOURCES
        src/gpu/GpuD3D9.cpp src/gpu/GpuD3D9.h
        src/scene/D3D9Renderer.cpp src/scene/D3D9Renderer.h
        src/render/D3dx9.cpp src/render/D3dx9.h src/render/GameEffects.cpp src/render/GameEffects.h
        src/render/UiGpuD3D9.cpp src/render/GammaPassD3D9.cpp src/render/AntiAliasPassD3D9.cpp src/render/ScreenFilterPassD3D9.cpp)
    set(OPENRASA_RENDERER_LIBRARIES d3d9)
endif()
find_package(SDL3_mixer CONFIG REQUIRED)    # sounds and music (the original used the Miles Sound System)
find_path(STB_INCLUDE_DIRS "stb_image_write.h" REQUIRED)   # gameclient.SaveScreenShot's JPEG (stb_image_write)
find_package(Freetype REQUIRED)               # UI text (UiCanvas, from RasaEdit): hinted glyphs like the game's GDI ones

# Developer tools (external/trrender/src/DevEnv.h): the logs, profilers, test hooks and tuning switches read through devEnv(). OFF - the
# default, and what the release workflow builds - leaves them all out, so players' builds carry none of them. Developers configure
# their build folders once with -DOPENRASA_DEVTOOLS=ON (the presets do not name the option, so it stays through later configures);
# the switches then come from the environment or an OpenRasa.dev file beside the executable.
option(OPENRASA_DEVTOOLS "Build the developer switches (logs, profilers, test hooks): devEnv / OpenRasa.dev" OFF)
if (OPENRASA_DEVTOOLS)
    add_compile_definitions(OPENRASA_DEVTOOLS=1)
else()
    add_compile_definitions(OPENRASA_DEVTOOLS=0)
endif()

# Heap audit (src/HeapAudit.cpp, a diagnostic): every heap block recorded with its call stack. Frame pointers everywhere, so the stacks
# can be walked.
option(OPENRASA_HEAPAUDIT "Build the heap audit (OPENRASA_HEAPAUDIT=<seconds,...> at run time)" OFF)
if (OPENRASA_HEAPAUDIT AND MSVC)
    add_compile_options(/Oy-)
endif()

# Tabula Rasa format library (archives, maps, models, textures, UI export; needs zlib from vcpkg). Shared with RasaEdit.
add_subdirectory(external/trformats)

# The renderer shared with RasaEdit (the gpu:: layer, the Renderer interface, the Vulkan renderer with ray tracing, the shaders; RasaEdit
# keeps the same copy in its external/trrender). The Direct3D 9 build leaves its Vulkan backend out and adds OpenRasa's.
if (OPENRASA_RENDERER STREQUAL "vulkan")
    set(TRRENDER_VULKAN ON CACHE BOOL "" FORCE)
else()
    set(TRRENDER_VULKAN OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(external/trrender)

# CPython 2.4.6 (the interpreter the original client embedded), static; runs the client's own scripts.
add_subdirectory(external/python24)

# libspeex 1.2.1 (the voice chat's codec, src/engine/VoiceChat.cpp), built from its unchanged sources.
add_subdirectory(external/speex)

if (MSVC)
    # Python code nests C calls deeply.
    set(OPENRASA_STACK_FLAGS "/STACK:16777216")
else()
    set(OPENRASA_STACK_FLAGS "")
endif()

add_executable(OpenRasa
    src/main.cpp
    src/engine/Engine.cpp src/engine/Engine.h src/engine/ClientVersion.h src/engine/Config.cpp src/engine/Config.h src/engine/BoostEnum.cpp src/engine/BoostEnum.h src/engine/PyProfile.cpp src/engine/PyProfile.h
    src/engine/Stub.cpp src/engine/Stub.h src/engine/PyCppObject.cpp src/engine/PyCppObject.h
    src/engine/UiManager.cpp src/engine/UiManager.h src/engine/UiPython.cpp src/engine/UiInput.cpp
    src/engine/PyMarshal.cpp src/engine/PyMarshal.h
    src/engine/EntityBody.cpp src/engine/EntityBody.h src/engine/Collision.cpp src/engine/Collision.h
    src/engine/Audio.cpp src/engine/Audio.h src/engine/Assets.cpp src/engine/Assets.h src/engine/CommandLine.cpp src/engine/CommandLine.h src/engine/Cursor.cpp src/engine/Cursor.h src/engine/World.cpp src/engine/World.h src/engine/Player.cpp src/engine/Player.h
    src/render/UiGpu.h src/render/GammaPass.h src/render/AntiAliasPass.h src/render/ScreenFilterPass.h
    # RasaEdit's renderer and scene (models, materials, animation, particles, lights), shared code
    src/scene/SceneView.cpp src/scene/SceneView.h src/scene/Avatar.cpp src/scene/Avatar.h src/scene/Beams.cpp src/scene/Beams.h
    src/scene/ParticleSim.cpp src/scene/ParticleSim.h src/scene/MarkerColours.h src/scene/WorldDatabase.h src/scene/DbConnection.h src/scene/WorldContent.cpp
    src/scene/SceneWidget.cpp src/scene/SceneWidget.h src/scene/SceneSettings.h
    src/engine/FontMetrics.cpp src/engine/FontMetrics.h
    src/engine/RichText.cpp src/engine/RichText.h
    src/engine/Catalogs.cpp src/engine/Catalogs.h
    src/engine/VoiceChat.cpp src/engine/VoiceChat.h
    src/engine/Rqs.cpp src/engine/Rqs.h
    src/net/Socket.cpp src/net/Socket.h src/net/AuthCrypt.cpp src/net/AuthCrypt.h src/net/BlowfishTables.h
    src/net/AuthClient.cpp src/net/AuthClient.h src/net/TrConnection.cpp src/net/TrConnection.h
    src/net/GameCrypt.cpp src/net/GameCrypt.h src/net/GameProtocol.cpp src/net/GameProtocol.h
    src/engine/UiCanvas.cpp src/engine/UiCanvas.h src/engine/UiRender.cpp src/engine/UiRender.h
    src/media/Bink.cpp src/media/Bink.h src/media/BinkData.h src/engine/MoviePlayer.cpp src/engine/MoviePlayer.h
    ${OPENRASA_RENDERER_SOURCES}
)
target_compile_definitions(OpenRasa PRIVATE OPENRASA_RENDERER_$<UPPER_CASE:${OPENRASA_RENDERER}>=1)
if (OPENRASA_HEAPAUDIT AND WIN32)
    target_sources(OpenRasa PRIVATE src/HeapAudit.cpp)
    target_compile_definitions(OpenRasa PRIVATE OPENRASA_HEAPAUDIT=1)
    target_link_libraries(OpenRasa PRIVATE psapi)
endif()
target_link_libraries(OpenRasa PRIVATE SDL3::SDL3 trrender ${OPENRASA_RENDERER_LIBRARIES} python24 trformats Freetype::Freetype SDL3_mixer::SDL3_mixer speex)
# Linux: the shared LGPL library (libmpg123) is looked for beside the executable once installed - the build's own RUNPATH is dropped
# at install, and without this the unpacked package could not start.
if (UNIX AND NOT APPLE)
    set_target_properties(OpenRasa PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
target_include_directories(OpenRasa PRIVATE ${STB_INCLUDE_DIRS})
target_sources(OpenRasa PRIVATE src/AppIcon.h)
if(WIN32)
    target_link_libraries(OpenRasa PRIVATE ws2_32)
    # The exe's icon (Explorer, shortcuts, taskbar): packaging/icon/openrasa.ico, made by tools/make_icon.py. The resource script is
    # written into the build folder with the icon's full path, so it does not depend on where rc.exe resolves relative paths.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/OpenRasa.rc" "1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/openrasa.ico\"\n")
    target_sources(OpenRasa PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/OpenRasa.rc")
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/OpenRasa.rc" APPEND PROPERTY OBJECT_DEPENDS
                 "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/openrasa.ico")
    # A window program, no console: the output goes to OpenRasa.log in the game folder (main.cpp openLogFile), as tabula_rasa.exe's
    # tabula_rasa.log; SDL_main.h supplies WinMain.
    set_target_properties(OpenRasa PROPERTIES WIN32_EXECUTABLE TRUE)
    if (OPENRASA_XP)
        target_link_options(OpenRasa PRIVATE /SUBSYSTEM:WINDOWS,5.01)
        # Large address aware, as tabula_rasa.exe is (its PE header: "Application can handle large (>2GB) addresses"): 4 GB of address
        # space on 64-bit Windows, 3 GB on XP booted with /3GB, 2 GB otherwise.
        target_link_options(OpenRasa PRIVATE /LARGEADDRESSAWARE)
        target_link_libraries(OpenRasa PRIVATE psapi)   # GetProcessMemoryInfo: psapi.dll on XP (kernel32 from Windows 7)
    endif()
endif()
if (APPLE)
    # macOS shows an icon (Finder, Dock, Launchpad) only for an application bundle: OpenRasa.app, with OpenRasa.icns in its Resources,
    # made at build time by macOS's own iconutil from the same PNGs as the Windows / Linux icons. The game folder is the one holding
    # OpenRasa.app (main.cpp findGameFolder).
    set(OPENRASA_ICONSET "${CMAKE_CURRENT_BINARY_DIR}/OpenRasa.iconset")
    set(OPENRASA_ICNS "${CMAKE_CURRENT_BINARY_DIR}/OpenRasa.icns")
    set(OPENRASA_ICON_PNGS "")
    set(OPENRASA_ICON_COPIES "")
    foreach (pair "16:icon_16x16" "32:icon_16x16@2x" "32:icon_32x32" "64:icon_32x32@2x" "128:icon_128x128" "256:icon_128x128@2x"
                  "256:icon_256x256")
        string(REPLACE ":" ";" pair "${pair}")
        list(GET pair 0 size)
        list(GET pair 1 name)
        list(APPEND OPENRASA_ICON_PNGS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/openrasa-${size}.png")
        list(APPEND OPENRASA_ICON_COPIES COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/openrasa-${size}.png"
             "${OPENRASA_ICONSET}/${name}.png")
    endforeach()
    add_custom_command(OUTPUT "${OPENRASA_ICNS}"
                       COMMAND ${CMAKE_COMMAND} -E rm -rf "${OPENRASA_ICONSET}"
                       COMMAND ${CMAKE_COMMAND} -E make_directory "${OPENRASA_ICONSET}"
                       ${OPENRASA_ICON_COPIES}
                       COMMAND iconutil -c icns -o "${OPENRASA_ICNS}" "${OPENRASA_ICONSET}"
                       DEPENDS ${OPENRASA_ICON_PNGS}
                       COMMENT "OpenRasa.icns")
    target_sources(OpenRasa PRIVATE "${OPENRASA_ICNS}")
    set_source_files_properties("${OPENRASA_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(OpenRasa PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "OpenRasa"
        MACOSX_BUNDLE_EXECUTABLE_NAME "OpenRasa"
        MACOSX_BUNDLE_ICON_FILE "OpenRasa.icns"
        MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.pmckeon.OpenRasa"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    # The linker signs the executable ad hoc, before the Info.plist and icon are in the bundle: sign the whole bundle again, or macOS
    # finds its signature does not cover them.
    add_custom_command(TARGET OpenRasa POST_BUILD COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:OpenRasa>" VERBATIM)
endif()
if (MSVC)
    # Python 2.4's C API takes char* for constant strings: allow string literals there.
    target_compile_options(OpenRasa PRIVATE /utf-8 /Zc:strictStrings-)
    # OpenRasa runs the scripts on a 16 MB fiber (main.cpp) and keeps the default 1 MB for its threads; pyrun runs them on its main thread.
    # OpenRasa.map beside the executable: function addresses for CPU profiles (WPR / xperf samples) without a debug build.
    target_link_options(OpenRasa PRIVATE /MAP)
endif()

# pyrun: imports modules from the game's scripts on the command line (VM development and testing).
add_executable(pyrun tools/pyrun.cpp)
target_include_directories(pyrun PRIVATE src)
target_link_libraries(pyrun PRIVATE python24 trformats)
if (MSVC)
    target_compile_options(pyrun PRIVATE /utf-8)
    target_link_options(pyrun PRIVATE ${OPENRASA_STACK_FLAGS})
endif()

# binkdump: decodes a Bink movie to raw yuv420p + f32 audio (checks src/media/Bink against ffmpeg).
add_executable(binkdump tools/binkdump.cpp src/media/Bink.cpp)
target_include_directories(binkdump PRIVATE src)

# ------------------------------------------------------------------------------------------
# Distribution: only OpenRasa (no tools or tests).
#   cmake --install out/build/release --prefix <folder>      the distributable files (e.g. straight into the game folder)
#   cmake --build out/build/release --target package         the same as OpenRasa-<version>-<platform>.zip / .tar.gz, files at
#                                                             the archive root, to unzip into the game folder
# Build the release preset first; the package takes the vcpkg release libraries.
# ------------------------------------------------------------------------------------------
if (DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    set(OPENRASA_VCPKG "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
endif()
if (WIN32 AND OPENRASA_VCPKG)
    # The executable with the DLLs it loads, found through its imports in vcpkg's bin folder (SDL3_mixer's codecs included);
    # Windows' own DLLs and the API sets stay out.
    install(TARGETS OpenRasa
            RUNTIME_DEPENDENCIES
                PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
                POST_EXCLUDE_REGEXES ".*[Ss][Yy][Ss][Tt][Ee][Mm]32.*" ".*[Ss][Yy][Ss][Ww][Oo][Ww]64.*"
                DIRECTORIES "${OPENRASA_VCPKG}/bin"
            RUNTIME DESTINATION .)
    # The Visual C++ runtime is not shipped: a PC without it installs Microsoft's Visual C++ Redistributable (README.md).
elseif (APPLE)
    # macOS: OpenRasa.app. Every vcpkg library is static there (the default arm64-osx triplet; OpenRasa is GPL-3, so the LGPL mpg123 may
    # be linked statically), so the bundle needs nothing beside it. Installing may rewrite the executable's load commands (rpaths), which
    # breaks the ad hoc signature the build gave the bundle - and Apple silicon refuses to start an executable whose signature does not
    # match: the installed bundle is signed again.
    install(TARGETS OpenRasa BUNDLE DESTINATION .)
    install(CODE "execute_process(COMMAND codesign --force --sign - \"\${CMAKE_INSTALL_PREFIX}/OpenRasa.app\" RESULT_VARIABLE r)
                  if (NOT r EQUAL 0)
                      message(FATAL_ERROR \"codesign of the installed OpenRasa.app failed\")
                  endif()")
elseif (OPENRASA_VCPKG)
    # Linux: the binary plus the shared libraries it takes from vcpkg (the LGPL ones, see the triplet); the system's libraries
    # (glibc, libstdc++, ...) stay out.
    install(TARGETS OpenRasa
            RUNTIME_DEPENDENCIES
                POST_INCLUDE_REGEXES ".*vcpkg_installed.*"
                POST_EXCLUDE_REGEXES ".*"
                DIRECTORIES "${OPENRASA_VCPKG}/lib"
            RUNTIME DESTINATION .
            LIBRARY DESTINATION .)
else()
    install(TARGETS OpenRasa RUNTIME DESTINATION . BUNDLE DESTINATION .)
endif()
if (OPENRASA_VCPKG)
    # Every installed library's copyright / licence file, as licenses/<port>.txt - vcpkg's own helpers and build-only tools left out.
    file(GLOB OPENRASA_COPYRIGHTS "${OPENRASA_VCPKG}/share/*/copyright")
    foreach (copyright IN LISTS OPENRASA_COPYRIGHTS)
        get_filename_component(port_dir "${copyright}" DIRECTORY)
        get_filename_component(port "${port_dir}" NAME)
        if (NOT port MATCHES "^(vcpkg-.*|gperf|yasm|nasm)$")
            install(FILES "${copyright}" DESTINATION licenses RENAME "${port}.txt")
        endif()
    endforeach()
endif()
install(FILES "external/python24/LICENSE" DESTINATION licenses RENAME "cpython-2.4.6.txt")   # built in (PSF licence)
install(FILES "external/speex/COPYING" DESTINATION licenses RENAME "speex.txt")               # built in (BSD)
install(FILES "README.md" DESTINATION . RENAME "OpenRasa-README.md")
install(FILES "LICENSE" DESTINATION . RENAME "OpenRasa-LICENSE.txt")
if (UNIX AND NOT APPLE)
    # Linux: a desktop entry needs the program's full path, which only exists once the package is unzipped into a game folder, so the
    # package carries a script that writes it (~/.local/share/applications/OpenRasa.desktop) and installs the icon (icon theme folder).
    install(PROGRAMS "packaging/linux/OpenRasa-install-desktop-entry.sh" DESTINATION .)
    foreach (size 16 32 48 64 128 256)
        install(FILES "packaging/icon/openrasa-${size}.png" DESTINATION OpenRasa-icons)
    endforeach()
endif()

# Package names: OpenRasa-<version>-windows-x64.zip, -windows-xp-x86.zip, -linux-x86_64.tar.gz, -macos-arm64.tar.gz (the tar keeps the
# bundle's executable bits).
if (OPENRASA_XP)
    set(OPENRASA_PLATFORM "windows-xp-x86")
    set(CPACK_GENERATOR "ZIP")
elseif (WIN32)
    set(OPENRASA_PLATFORM "windows-x64")
    set(CPACK_GENERATOR "ZIP")
elseif (APPLE)
    string(TOLOWER "macos-${CMAKE_SYSTEM_PROCESSOR}" OPENRASA_PLATFORM)
    set(CPACK_GENERATOR "TGZ")
else()
    string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" OPENRASA_PLATFORM)
    set(CPACK_GENERATOR "TGZ")
endif()
set(CPACK_PACKAGE_NAME "OpenRasa")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "OpenRasa-${PROJECT_VERSION}-${OPENRASA_PLATFORM}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)   # files at the archive root: unzip straight into the game folder
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/package")
# The version in the package name comes from git when the package is made (tag, commits since, commit; cmake/PackageVersion.cmake).
set(CPACK_VERSION_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(CPACK_VERSION_PLATFORM "${OPENRASA_PLATFORM}")
set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PackageVersion.cmake")
include(CPack)
