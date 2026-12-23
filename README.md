# OpenRasa

An open-source client for **Tabula Rasa** (2007 MMO), for use with the [Rasa.NET](https://github.com/InfiniteRasa/Rasa.NET) server
emulator. It needs an installed copy of the game (client 1.16.5.0): OpenRasa ships no game data and reads the game's own archives,
maps and scripts.

## Layout

| Path | |
|---|---|
| `src/` | The client |
| `tools/pyrun.cpp` | Imports modules of the game's scripts and reports failures (development) |
| `tools/binkdump.cpp` | Decodes a Bink movie to raw yuv420p + f32le audio (checks `src/media/Bink` against ffmpeg) |
| `external/python24/` | CPython 2.4.6 (`Include`, `Objects`, `Parser`, `Python`, `Modules`, `PC`), built as a static library; changes marked "OpenRasa" |
| `src/scene/` | RasaEdit's renderer and SceneView (shared code; `SceneWidget` is OpenRasa's) |
| `shaders/` | OpenRasa's own shaders (`python shaders/build_shaders.py <dxc>`, DXC with SPIR-V) |
| `external/trformats/` | Tabula Rasa format library (shared with RasaEdit) |

## Building

The scripts below find everything themselves - no configuration and no environment variables are needed. The only optional one is
`VCPKG_ROOT`: set it to use a vcpkg clone you already have. The first build compiles every library through vcpkg (several minutes on
Windows, about 20 on Linux); later builds take seconds.

### Windows

Install, if you do not have them:

1. Visual Studio - either [Visual Studio Community](https://visualstudio.microsoft.com/vs/community/) (free) or, without the IDE, the
   free [Build Tools for Visual Studio](https://visualstudio.microsoft.com/visual-cpp-build-tools/), 2022 or later. In the Visual
   Studio Installer choose the **Desktop development with C++** workload; keep its **C++ CMake tools for Windows** and
   **vcpkg package manager** components ticked (they are by default).
2. [Git for Windows](https://git-scm.com/download/win), to get the source (`git clone`); vcpkg uses it too.

Then get the source, and in its folder double-click `build.cmd`, or run it from any terminal:

```
build.cmd
build.cmd package
```

It locates Visual Studio with Microsoft's `vswhere`, loads its compiler environment, uses its CMake and vcpkg, configures the `release`
preset and builds `out\build\release\OpenRasa.exe`; `package` also makes `out\build\release\package\OpenRasa-<version>-windows-x64.zip`.
It waits for a key at the end (set `BUILD_NOPAUSE=1` to skip). By hand, the same steps run in a "Developer PowerShell for VS" (a plain
PowerShell has no compiler environment), with `VCPKG_ROOT` set to a vcpkg folder: `cmake --preset release`, then
`cmake --build out/build/release`.

### Linux

Any 64-bit distribution works. Install the compiler (a C++20 compiler: GCC 13 or newer), CMake 3.21 or newer, Ninja, git, the tools
vcpkg builds libraries with, and the development packages SDL3 builds against. Pick your package manager:

Debian, Ubuntu, Linux Mint, Pop!_OS and others using `apt`:

```
sudo apt install build-essential cmake ninja-build git curl zip unzip tar pkg-config autoconf autoconf-archive automake libtool \
    python3 python3-venv python3-pip nasm bison flex autopoint gettext libltdl-dev perl \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
    libwayland-dev wayland-protocols libegl1-mesa-dev libgl1-mesa-dev libdrm-dev libgbm-dev \
    libasound2-dev libpulse-dev libudev-dev libdbus-1-dev libibus-1.0-dev libvulkan-dev mesa-vulkan-drivers
```

Fedora, RHEL-like and others using `dnf`:

```
sudo dnf install gcc gcc-c++ make cmake ninja-build git curl zip unzip tar pkgconf-pkg-config autoconf autoconf-archive automake \
    libtool python3 python3-pip nasm bison flex gettext-devel libtool-ltdl-devel perl \
    alsa-lib-devel pulseaudio-libs-devel libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXi-devel \
    libXScrnSaver-devel libXtst-devel libxkbcommon-devel wayland-devel wayland-protocols-devel mesa-libEGL-devel \
    mesa-libGL-devel libdrm-devel mesa-libgbm-devel systemd-devel dbus-devel ibus-devel vulkan-devel
```

Arch, Manjaro, EndeavourOS and others using `pacman`:

```
sudo pacman -S --needed base-devel cmake ninja git curl zip unzip tar pkgconf autoconf autoconf-archive automake libtool \
    python python-pip nasm bison flex gettext perl alsa-lib libpulse libx11 libxext libxrandr libxcursor libxi libxss libxtst \
    libxkbcommon wayland wayland-protocols mesa libdrm systemd dbus ibus vulkan-headers vulkan-icd-loader
```

openSUSE and others using `zypper`:

```
sudo zypper install gcc-c++ make cmake ninja git curl zip unzip tar pkg-config autoconf autoconf-archive automake libtool \
    python3 python3-pip nasm bison flex gettext-tools perl alsa-devel libpulse-devel libX11-devel libXext-devel \
    libXrandr-devel libXcursor-devel libXi-devel libXss-devel libXtst-devel libxkbcommon-devel wayland-devel \
    wayland-protocols-devel Mesa-libEGL-devel Mesa-libGL-devel libdrm-devel libgbm-devel systemd-devel dbus-1-devel \
    ibus-devel vulkan-devel
```

The `apt` list is tested (Ubuntu 24.04); the others are assembled from the same needs and SDL's own per-distribution lists
([README-linux](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md)) and are not tested - if a name differs on your
distribution, its package search finds the equivalent. For other package managers install the equivalents of these.

Then get the source and, in its folder, run:

```
./build.sh
./build.sh package
```

It checks the tools first and, when one is missing, prints the install command above for the package manager it finds; it uses
`VCPKG_ROOT`, else a `vcpkg` on PATH, else clones vcpkg into `out/vcpkg`. It builds `out/build/release/OpenRasa`; `package` also makes
`out/build/release/package/OpenRasa-<version>-linux-x86_64.tar.gz`.

### macOS

Apple silicon (arm64). Install Xcode's command line tools (`xcode-select --install`) and, from [Homebrew](https://brew.sh):

```
brew install cmake ninja pkg-config autoconf autoconf-archive automake libtool
```

Then run `./build.sh` or `./build.sh package` as on Linux. It builds `out/build/release/OpenRasa.app`; `package` also makes
`out/build/release/package/OpenRasa-<version>-macos-arm64.tar.gz`. Not tested from the package yet.

## Running

Unzip the release package (`OpenRasa-<version>-<platform>.zip` / `.tar.gz`) straight into the game folder (the one holding `tabula_rasa.cfg`). It adds `OpenRasa.exe` with its libraries, `OpenRasa-README.md`, `OpenRasa-LICENSE.txt` and `licenses/`; none of the game's own files are replaced. On macOS the package holds `OpenRasa.app` instead of `OpenRasa.exe`.

Requirements: Windows 10 or later (64-bit) with a Vulkan driver and the Microsoft Visual C++ Redistributable for Visual Studio
2015-2022 (x64), which most PCs already have - if OpenRasa reports a missing `VCRUNTIME140.dll` / `MSVCP140.dll`, install it from
Microsoft (https://aka.ms/vs/17/release/vc_redist.x64.exe). Linux: a 64-bit distribution with a Vulkan driver, X11 or Wayland,
PulseAudio / PipeWire or ALSA. Windows XP SP3 or later (32-bit): the `windows-xp-x86` package, which draws with Direct3D 9 like the
original client (no ray tracing or other OpenRasa graphics extras). Like the original client it needs Microsoft's DirectX 9.0c
runtime (`d3dx9_33.dll`), which the game's installer put on the PC; on a fresh Windows install, install the "DirectX End-User
Runtimes (June 2010)" from Microsoft first - without it only the UI and the sky are drawn.

macOS (Apple silicon): OpenRasa needs a Vulkan driver, which the package does not include - install the
[LunarG Vulkan SDK](https://vulkan.lunarg.com/sdk/home#mac). The app is not signed by an identified developer, so macOS blocks it the
first time: open it from Finder with right-click > Open (or allow it under System Settings > Privacy & Security), or run
`xattr -dr com.apple.quarantine OpenRasa.app` in the game folder.

Start `OpenRasa` from the game folder, put it beside the game's executable, or give the folder as its argument.

Its output goes to `OpenRasa.log` in the game folder. When the output is redirected to a file or a pipe it stays there and no log is written.

It takes tabula_rasa.exe's own command-line options (`src/engine/CommandLine.h`): `/NoPatch` (accepted; there is no patcher,
so it is not needed), `/AuthServer=<host:port>` (written to login.cfg), `/NoEULA`, `/autologin=<file>` (an INI with `[AutoLogin]`
`User`, `Password`, `Character`, `Server`), `/user=`, `/password=`, `/character=` and `/server=<id>` (a user name, password or
server skips the intro movies and logs in). For example: `OpenRasa "E:\Games\Tabula Rasa" /NoPatch /AuthServer=localhost:2106`.

## OpenRasa settings

Set these in `client.cfg` in the game folder, under `[Options]` (OpenRasa writes them back when it saves the options):

- `Client.Graphics.BorderlessFullscreen = True` - fullscreen as a borderless window at the desktop resolution, so clicking another
  monitor does not minimise the game. Default `False` (normal fullscreen).

The settings below can also be changed in game with a chat command (typed in the chat box, with the leading `/`). The change applies
at once, is saved to `client.cfg`, and the chat window confirms it. On / off commands switch when typed alone, or take `on` / `off`.
Every one is off by default, so OpenRasa looks and runs like the original client until you turn it on.

| Command | What it does | `client.cfg` key (default) |
|---|---|---|
| `/cl_reflections` | Water reflects the world. The original client has this option but never draws reflections; needs Refractions on. A Video Quality preset turns it off. | `Client.Graphics.Reflections` (`False`) |
| `/cl_aniso [0-16]` | Anisotropic texture filtering: sharper ground and walls at shallow angles. `0` off, `2`, `4`, `8` or `16`; alone switches between off and 16. | `Client.Graphics.AnisotropicFiltering` (`0`) |
| `/cl_bloom [on/off/0-400]` | A glow halo around bright lights and glowing surfaces, in percent of the normal strength. Needs Deferred Lighting. | `Client.Graphics.Bloom` (`0`) |
| `/cl_hqterrain` | The game's high-quality terrain shading (normal maps, specular and glow on terrain). Needs Deferred Lighting. | `Client.Graphics.HighQualityTerrain` (`False`) |
| `/cl_softparticles` | Smoke, fire and other particles fade where they meet the ground or walls instead of cutting a hard line. | `Client.Graphics.SoftParticles` (`False`) |
| `/cl_fxaa` | FXAA edge smoothing in place of the game's own anti-aliasing. | `Client.Graphics.FXAA` (`False`) |
| `/cl_pvs` | Uses the maps' visibility data to skip drawing what the camera cannot see (the original client never loads it). | `Client.Graphics.PVS` (`False`) |
| `/cl_fps` | The Performance Tracker shows the true frame rate instead of the game's averaged figure (which cannot read above about 166). | `Client.Graphics.TrueFramerate` (`False`) |
| `/cl_fpscap <10-1000>` | Caps the frame rate; `/cl_fpscap off` removes the cap. With a FreeSync / G-Sync monitor, set it a few frames below the monitor's refresh rate (e.g. 141 at 144 Hz) with VSync on. | `Client.Graphics.FrameRateCap` (`0` = no cap) |

Ray tracing (Vulkan, on graphics cards and drivers with ray queries; not on macOS or the Windows XP build - the commands then say
so). Experimental:

| Command | What it does | `client.cfg` key (default) |
|---|---|---|
| `/rt` | All ray tracing features below on or off together (shadows, reflections, sky, glow, bounce). | the keys below |
| `/rt low`, `/rt medium`, `/rt high` | Ray tracing quality; lower is faster. | `Client.Graphics.RayTracing.Quality` (`High`) |
| `/rt_shadows` | Ray traced shadows in place of the shadow maps. | `Client.Graphics.RayTracing.Shadows` (`False`) |
| `/rt_reflections` | Ray traced reflections on water, glass and shiny surfaces. | `Client.Graphics.RayTracing.Reflections` (`False`) |
| `/rt_glossy` | With `/rt_reflections`: stronger reflections at grazing angles and blurred ones on rough surfaces; off keeps the game's own reflection strength. | `Client.Graphics.RayTracing.Glossy` (`True`) |
| `/rt_sky` | Sky light dimmed near walls and under trees and roofs. | `Client.Graphics.RayTracing.Sky` (`False`) |
| `/rt_glow` | Glowing surfaces, particles and projectiles light what is around them. | `Client.Graphics.RayTracing.Glow` (`False`) |
| `/rt_bounce` | Light bounced back from lit surfaces onto their surroundings. | `Client.Graphics.RayTracing.Bounce` (`False`) |
| `/rt_glowpower <0-1000>` | How strongly glowing surfaces light their surroundings with `/rt_glow`, in percent (100 = normal); alone it shows the current value. | `Client.Graphics.RayTracing.GlowPower` (`100`) |
| `/rt_placed` | The maps' placed lights in the ray tracing; on at start (switch off to compare). | not saved |
| `/rt_view` | A debug view of the ray traced lighting. | not saved |

Debug views (not saved; each replaces the last, `/dl_showresult` returns to the normal picture). The original client's views work as
in the original (`/dl_shownormals`, `/dl_showdepth`, `/dl_showdiffuse`, `/dl_showspecpower`, `/dl_showspecintensity`, `/dl_showglow`,
`/dl_showedges`, `/dl_showdifflight`, `/dl_showspeclight`, `/dl_showlight`, `/dl_overdraw`, `/dl_overdrawexpert`, `/dl_complexity`,
`/dl_hqt`; most need Deferred Lighting on). OpenRasa adds:

| Command | What it shows |
|---|---|
| `/dl_showglowlight` | Only the light glowing surfaces cast with `/rt_glow`, on black. |
| `/dl_showbouncelight` | Only the bounced light from `/rt_bounce`. |
| `/dl_showbloom` | Only the light the bloom (`/cl_bloom`) adds. |
| `/dl_showbloomsource` | What the bloom takes as its source. |
| `/dl_showbloomkinds` | The bloom's sources colour-coded over a dim grey scene. |
| `/dl_darkroom` | Every light off, so only glowing materials and their bloom show. |

## Differences from the original client

OpenRasa plays like the original client, with these deliberate fixes:

- Slow mouse movement turns the camera; the original dropped small movements (worst at high resolutions).
- The camera zoom is remembered at logout; the original brought it back one logout late.
- Changing the animation detail option takes effect at once; the original needed a restart.
- With real-time quality scaling off, plants and grass are drawn at full density; the original stayed at half.
- Copy, cut, paste and select all (Ctrl + C / X / V / A) work in text boxes; the original ignored them.
- Objects' looping sounds (ponds, machines) come from where the object is; the original played some from the object's corner.
- After an alt-tab out of fullscreen the game keeps running; the original stopped until it had the focus again.
- Any keyboard key, extra mouse buttons and the tilt wheel can be bound to actions.
- The Performance Tracker's memory figure shows the memory OpenRasa actually uses.
- The Performance Tracker can show the true frame rate (`/cl_fps`), and the frame rate can be capped (`/cl_fpscap`).

## Licence

GPL-3.0-or-later (`LICENSE`). CPython 2.4.6 is under the Python Software Foundation licence (`external/python24/LICENSE`). The Bink
decoder (`src/media/Bink.cpp`, `BinkData.h`) is ported from FFmpeg's (LGPL-2.1-or-later), used under the GPL as its section 3 allows.
In the package the licence is `OpenRasa-LICENSE.txt` and the libraries' licences are in `licenses/` (libspeex, BSD, is built in too). Tabula Rasa's game files are not part of OpenRasa and are not included.
