# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

ProGearSDK is a game engine SDK for the NeoGeo AES/MVS console (Motorola 68000 @ 12MHz, no FPU). It provides abstractions for building games using Scenes, Actors, and Cameras.

## Build Commands

```bash
# Build everything (Core + HAL + SDK library + all demos)
make

# Build only the Core library (outputs core/build/libneogeo_core.a)
make core

# Build Core and HAL library (outputs hal/build/libneogeo.a)
make hal

# Build Core, HAL, and ProGear library (outputs progear/build/libprogearsdk.a)
make progear

# Build and run a demo in MAME
cd demos/showcase && make mame

# Code quality
make format       # Auto-format all source files
make format-check # Check formatting (CI)
make lint         # Static analysis with cppcheck
make test         # Host unit tests
make check        # format-check + lint + test
make test-rom     # Test cartridges and demos in headless MAME

# Debug build: NG_LOG, NG_ASSERT, overflow reports, crash screen
make clean && make mame NG_DEBUG=1
```

Shared build rules live in `mk/`: `toolchain.mk` (compiler flags, the only place
to change them), `lib.mk` (library rules) and `game.mk` (cartridge rules). The
compiler must be a bare-metal `m68k-elf-gcc`; Linux-targeted ones emit misaligned
accesses and are refused.

ROM tests are in `tests/rom/src/test_*.c`. Each is a cartridge that checks real
VRAM and palette state with `RT_CHECK` and times code with `RT_TIME`. Add a case
there for any change that touches hardware state.

## Architecture

### Three-Layer Design

The codebase is split into three libraries:

1. **Core (Foundation Library)** - `core/` directory
   - Foundational types, math, and memory utilities
   - No hardware dependencies
   - Output: `core/build/libneogeo_core.a`
   - Headers use `ng_` prefix (e.g., `ng_types.h`, `ng_math.h`)

2. **HAL (Hardware Abstraction Layer)** - `hal/` directory
   - Low-level NeoGeo hardware access
   - Depends on Core
   - Output: `hal/build/libneogeo.a`
   - Headers use `ng_` prefix (e.g., `ng_sprite.h`, `ng_palette.h`)

3. **ProGear (Game Engine)** - `progear/` directory
   - High-level game abstractions (scenes, actors, cameras)
   - Depends on Core and HAL
   - Output: `progear/build/libprogearsdk.a`

### Core Modules (`core/include/`)

- `ng_types.h` - Base types (u8, u16, u32, s8, s16, s32)
- `ng_math.h` - Fixed-point math, trig tables, vectors
- `ng_arena.h` - Bump-pointer arena allocator
- `ng_rand.h` - Pseudo-random numbers
- `ng_string.h` - memcpy, memset, memmove, string comparison
- `ng_log.h` - Messages and assertions for debug builds (`NG_DEBUG=1`)
- `neogeo_core.h` - Master header (includes all Core modules)

### HAL Modules (`hal/include/`)

- `ng_hardware.h` - Hardware registers, VRAM access, BIOS
- `ng_color.h` - 16-bit color format manipulation
- `ng_palette.h` - Palette RAM management
- `ng_sprite.h` - Sprite Control Block operations
- `ng_vramq.h` - VRAM command queue, uploaded in VBlank
- `ng_fix.h` - Fix layer (text) rendering
- `ng_copper.h` - Register writes at chosen scanlines (raster.h is built on it)
- `ng_interrupt.h` - VBlank and timer interrupt handlers
- `ng_input.h` - Controller input with edge detection, buffered presses, motions
- `ng_audio.h` - Sound effects (ADPCM-A), streamed music (ADPCM-B), sequenced songs (FM, SSG)
- `ng_bank.h` - Switchable P-ROM banks
- `ng_arcade.h` - Coins, start buttons, attract mode, soft DIPs
- `ng_save.h` - Save data in backup RAM and on memory cards
- `ng_bios.h`, `ng_system.h`, `ng_memcard.h`, `ng_sram.h` - What those two are built on
- `neogeo_hal.h` - Master header (includes Core + all HAL modules)

### ProGear Modules (`progear/include/`)

- `actor.h` - Scene actors (sprites with animation), their height above the ground, shadows
- `scene.h` - World management and rendering, depth on a street (`NGSceneSetGround`)
- `screen.h` - Title, game, game over: modes with init, update and cleanup
- `level.h` - Palettes that levels share: `levels` in assets.yaml, `NGLevelLoad()`
- `camera.h` - Viewport into the scene
- `parallax.h` - Parallax background layers
- `tilemap.h` - Tile-based levels with collision
- `collision.h` - Collision bits of tiles
- `physics.h` - Rigid body physics
- `hitbox.h` - Boxes from assets.yaml, attacks that hit each target once, volumes
- `pool.h` - Fixed pools of entities with actors
- `lighting.h` - Palette effects (day/night, flash)
- `dynlight.h` - Lights at a place in the scene, and what they do to a palette
- `lit.h` - Decides which palettes and floor zones follow those lights in which frame
- `raster.h` - Effects that change from line to line (gradients, waves, floors)
- `graphic.h` - Low-level sprite rendering, sprite batch for particles
- `rig.h`, `scaler3d.h`, `flipbook.h` - Jointed figures and ropes, sprites in 3D, long animations
- `visual.h` - Visual asset structures
- `spring.h` - Animation easing
- `ui.h` - Menu system
- `hud.h` - Gauges, counters, credits and text boxes on the fix layer
- `transition.h` - Covers the screen tile by tile and shows it again: wipes, dither, diamonds, burning edges
- `sprite_text.h` - Large text made of sprites
- `flapboard.h` - Boards of split flaps, as in old stations: letters flip until the right one is there
- `engine.h` - Game loop lifecycle
- `debug.h` - Frame time, profiler zones, sprite budget, box overlays
- `progear.h` - Master header (includes HAL + all ProGear modules)

### Core Abstractions

- **Scene**: Infinite canvas with X (right+), Y (down+, max 512px), Z (render order) coordinates
- **Actor**: Visual objects created from assets, positioned with fixed-point coordinates
- **Camera**: 320x224 viewport into the scene

### Rendering

Setters only record what changed. `NGEngineFrameEnd()` works out the VRAM writes
and queues them (`ng_vramq.h`); the next `NGEngineFrameStart()` uploads the queue
in VBlank. With `NGEngineLimits.frames_ahead` a finished queue is sealed and the VBlank
interrupt uploads it, while the game works on the next frame (`engine.c`, "Working ahead").
Do not write VRAM directly from engine code. Tile maps of visual
assets are stored column by column so that VBlank can copy them from ROM.
`progear/src/graphic_internal.h` describes how graphics get their sprites.

The fix layer is drawn on directly, not through the queue. While a transition (`transition.c`)
runs or covers the screen, `ng_fix_layer` sends all of that to a hidden copy of the layer in VRAM,
and `transition.c` alone writes what one sees. Draw on the fix layer with `ng_fix.h`, or do the
same as it: write to `ng_fix_layer` and call `_NGFixDrawsAt()`. `tools/gen_transitions.py` draws the
tiles and works out the maps.

### System ROM

`crt0.s` has the cartridge header and the entry points for the system ROM.
`SYSTEM_IO` runs once per frame, after the VRAM upload, and calls `PLAYER_START` and
`COIN_SOUND`. `hal/bios/bios.s` is a small system ROM that behaves like an arcade board.
`make mame` uses it if there is no `neogeo.zip` in `NEOGEO_BIOS_PATH`, and the ROM tests
always do; extend it when a test needs more of the real one. `rt_press()` presses a button of
the emulated machine from inside a test, and `rt_dip()` turns a switch of the board.
A coin in the attract mode starts the program again. Nothing survives that but the save block, whose
header (`ng_save.c`) notes how the program ended, for the sound of the coin (`ng_arcade.c`).

### Dynamic Light

`dynlight.h` works out one palette in the light of all lamps that reach it. There can be eight, and
with up to four in reach that takes 10 to 40 lines.
`lit.c` decides at the end of a frame who gets one, by the lines that are left
(`_NGEngineLinesToDeadline`), turns, priorities, and whether a light that reaches the thing has
changed. Games register actors, tilemap floors and layers with `mode: lit` once and only move them
and the lights. Beams (`NGDynLightSetBeams`) are kept apart from other light, so that a beam that
moves does not make lit.c work out the rest again.
`NGLitPrepare()` works out the light of another world into the palette bank that nobody sees, and
`NGLitSwitch()` shows it in one picture (`_NGPalUseBoth()` in `ng_palette.h`). As long as both
banks are in use, `ng_palette.c` writes everything to both, but palettes that are prepared only to
the one that shows.
Put new work that can wait behind the same clock instead of doing it in every frame;
`_NGCameraZoom()` paces zooms that way.

### Fixed-Point Math

The 68000 has no FPU. All positions and physics use fixed-point:
- `fixed` (16.16): 32-bit, use `FIX(n)` to convert integers
- `fixed16` (8.8): 16-bit, use `FIX16(n)`
- `FIX_MUL(a, b)` for multiplication (optimized for m68k)
- Angles: 0-255 represents 0-360 degrees

### Asset Pipeline

Assets are defined in `assets.yaml` and processed by `tools/progear_assets.py`:
- Visual sprites generate C-ROM data and `progear_assets.h`
- `mode: lit` makes backgrounds that lights shine on place by place
- `mode: highcolor` gives each 16x16 tile the best of up to `max_palettes` palettes
- Audio samples generate V-ROM data, songs (`tools/ngsong.py`) go into the Z80 ROM
- Terrain (from `tilemaps:` section, Tiled TMX format) generates collision and tile data
- Lighting presets pre-bake palette variants
- `levels:` lists what belongs to a level. Palettes of different levels get the same numbers

`tools/README.md` documents every setting. The generated header is included as `<progear_assets.h>` and contains `NGVisualAsset_*` structs.

### Directory Structure

```
ProGearSDK/
├── core/                 # Foundation Library (types, math, memory)
│   ├── include/          # Core public headers (ng_types.h, ng_math.h, ng_arena.h)
│   ├── src/              # Core implementation
│   └── build/            # Output: libneogeo_core.a
├── hal/                  # Hardware Abstraction Layer
│   ├── include/          # HAL public headers (ng_*.h)
│   ├── src/              # HAL implementation
│   ├── bios/             # Small system ROM for MAME
│   └── build/            # Output: libneogeo.a
├── progear/              # Game Engine
│   ├── include/          # ProGear public headers
│   ├── src/              # ProGear implementation
│   └── build/            # Output: libprogearsdk.a
├── demos/
│   ├── showcase/         # Feature demo
│   ├── tidebreaker/      # One-scene game that uses every feature; art/ draws its assets
│   ├── template/         # Starter template
│   └── hal-template/     # Starter template without the engine
├── mk/                   # Shared build rules
├── tests/                # Host unit tests; rom/ holds MAME test cartridges
└── tools/                # Asset pipeline and cartridge packer
```

### Demo Structure

```
demos/showcase/
├── assets.yaml       # Asset definitions
├── src/main.c        # Entry point
└── build/gen/        # Generated: progear_assets.h, ROM data
```

## Documentation

Each layer has a README that shows its modules in use, `tools/README.md` has the asset format,
and `mainpage.md` is the front page of the API documentation (`make docs`, Doxygen).
`tests/test_docs.py` runs with `make test`: names and argument counts in the READMEs have to
match the headers, every header has to be listed in the README of its layer, in `mainpage.md`
and here, `make` targets have to exist, and settings of `assets.yaml` have to be documented.
It cannot check numbers. When a change makes something faster or slower, look for them.

## Hardware Constraints

- 320x224 resolution, 381 sprites (96 per scanline)
- TVs cut off the edges: text, gauges and portraits belong into the safe area (from `NG_FIX_SAFE_LEFT`
  in tiles, `NG_SAFE_LEFT` in pixels), the background fills everything. `make mame TV=1` shows what is left
- 256 palettes of 16 colors each
- Fix layer: 40x32 tiles for text/HUD (always on top)
- Scene Y-axis limited to 512 pixels due to hardware

## Type Conventions

- `u8`, `u16`, `u32`: unsigned integers
- `s8`, `s16`, `s32`: signed integers
- `fixed`, `fixed16`: fixed-point types
- `NGActorHandle`, `NGTilemapHandle`: opaque handles to SDK objects
