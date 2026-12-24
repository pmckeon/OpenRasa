# OpenRasa changelog

## 2.1.2

Changes since 2.1.1.

### Fixed
- A dark world with the camera at the feet on a computer set to a language with a decimal comma (Russian, German, French, ...), on Windows and Linux.
- Text handling follows the original client on every Windows language: non-English letters in config files and mod data are read as the original reads them.

## 2.1.1

Changes since 2.1.0.

### New
- **`/cl`** on its own lists the `/cl_` setting commands in the chat; a mistyped `/cl_` command says so and lists them too.

### Fixed
- Walking and turning are smoother, and mouse look follows the Windows pointer speed and acceleration as the original does.
- Running and turning round no longer jitters on the Windows XP build.
- Water turning clear with rainbow speckles after alt-tabbing (Windows XP build, Intel graphics).
- Walls and floors drawn pale and see-through in places, e.g. the Lamna Armory (Windows XP build).

## 2.1.0

Changes since 1.0.26 (2.0.0 was not published separately).

### New
- **Windows XP build**: 32-bit, Direct3D 9, drawn with the game's own effects. It needs the DirectX 9.0c runtime.
- **macOS build** (Apple silicon).
- **Ray tracing** (Vulkan, experimental): shadows, reflections, sky occlusion, glow lighting and bounce light, through `/rt` and
  `/rt_*` commands.
- **Graphics options**: `/cl_bloom`, `/cl_aniso`, `/cl_hqterrain`, `/cl_softparticles`, `/cl_fxaa`, `/cl_pvs`, `/cl_reflections`.
- **Frame rate**: `/cl_fps` shows the true frame rate, and `/cl_fpscap` caps it.
- **Debug views**: `/dl_showglowlight`, `/dl_showbouncelight`, `/dl_showbloom`, `/dl_showbloomsource`, `/dl_showbloomkinds`,
  `/dl_darkroom`.
- **Text boxes**: copy, cut, paste and select all work.
- **Placed lights**: every light in view is drawn; the limit of 32 is gone.
- **Clutter**: grass and flowers grow in instead of popping.

### Fixed
- Objects popping in or vanishing early at their view distance.
- Shadows coming and going as the camera turned.
- Players falling through floors after a map change.
- A memory leak that crashed the Windows XP build after long play.
- Pieces without normals drawn black, and over-bright light cones.
- Object sounds playing from the wrong spot.
- Interface text and layout now match the original's.
- Running flat out with sound on while minimised.
- Sinking into the ground while walking at low Terrain Quality (Windows XP build).
- Stutter when turning quickly (Windows XP build).

### Performance
- Faster frames in both builds.
