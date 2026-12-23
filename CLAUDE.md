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
- `ng_log.h` - Messages and assertions for debug builds (`NG_DEBUG=1`)
- `neogeo_core.h` - Master header (includes all Core modules)

### HAL Modules (`hal/include/`)

- `ng_hardware.h` - Hardware registers, VRAM access, BIOS
- `ng_color.h` - 16-bit color format manipulation
- `ng_palette.h` - Palette RAM management
- `ng_sprite.h` - Sprite Control Block operations
- `ng_vramq.h` - VRAM command queue, uploaded in VBlank
- `ng_fix.h` - Fix layer (text) rendering
- `ng_input.h` - Controller input with edge detection
- `ng_audio.h` - ADPCM-A/B audio playback
- `ng_arcade.h` - Coins, start buttons, attract mode, soft DIPs
- `ng_save.h` - Save data in backup RAM and on memory cards
- `neogeo_hal.h` - Master header (includes Core + all HAL modules)

### ProGear Modules (`progear/include/`)

- `actor.h` - Scene actors (sprites with animation)
- `scene.h` - World management and rendering
- `camera.h` - Viewport into the scene
- `parallax.h` - Parallax background layers
- `tilemap.h` - Tile-based levels with collision
- `physics.h` - Rigid body physics
- `lighting.h` - Palette effects (day/night, flash)
- `dynlight.h` - Lights at a place in the scene, and what they do to a palette
- `lit.h` - Decides which palettes and floor zones follow those lights in which frame
- `raster.h` - Effects that change from line to line (gradients, waves, floors)
- `graphic.h` - Low-level sprite rendering
- `visual.h` - Visual asset structures
- `spring.h` - Animation easing
- `ui.h` - Menu system
- `hud.h` - Gauges, counters and text boxes on the fix layer
- `sprite_text.h` - Large text made of sprites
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

### System ROM

`crt0.s` has the cartridge header and the entry points for the system ROM.
`SYSTEM_IO` runs once per frame, after the VRAM upload, and calls `PLAYER_START` and
`COIN_SOUND`. `tests/rom/bios/bios.s` is a stub of the system ROM that behaves like
an arcade board; extend it when a test needs more of the real one.

### Fixed-Point Math

The 68000 has no FPU. All positions and physics use fixed-point:
- `fixed` (16.16): 32-bit, use `FIX(n)` to convert integers
- `fixed16` (8.8): 16-bit, use `FIX16(n)`
- `FIX_MUL(a, b)` for multiplication (optimized for m68k)
- Angles: 0-255 represents 0-360 degrees

### Asset Pipeline

Assets are defined in `assets.yaml` and processed by `tools/progear_assets.py`:
- Visual sprites generate C-ROM data and `progear_assets.h`
- Audio samples generate V-ROM data
- Terrain (from `tilemaps:` section, Tiled TMX format) generates collision and tile data
- Lighting presets pre-bake palette variants

Generated header is included as `<progear_assets.h>` and contains `NGVisualAsset_*` structs.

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
│   └── build/            # Output: libneogeo.a
├── progear/              # Game Engine
│   ├── include/          # ProGear public headers
│   ├── src/              # ProGear implementation
│   └── build/            # Output: libprogearsdk.a
├── demos/
│   ├── showcase/         # Feature demo
│   ├── tidebreaker/      # One-scene game that uses every feature; art/ draws its assets
│   ├── rottenapple/      # Beat 'em up with large characters; art/ makes its assets from drawings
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

## Hardware Constraints

- 320x224 resolution, 381 sprites (96 per scanline)
- 256 palettes of 16 colors each
- Fix layer: 40x32 tiles for text/HUD (always on top)
- Scene Y-axis limited to 512 pixels due to hardware

## Type Conventions

- `u8`, `u16`, `u32`: unsigned integers
- `s8`, `s16`, `s32`: signed integers
- `fixed`, `fixed16`: fixed-point types
- `NGActorHandle`, `NGTilemapHandle`: opaque handles to SDK objects
