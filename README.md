# ProGearSDK

A modern game engine SDK for the NeoGeo AES/MVS.

> **Warning: Alpha Software**
>
> This project is incomplete and under active development. Expect bugs, missing features, and breaking changes without notice. Suitable only for hobbyist experimentation.
>
> **No support is provided.** Issues and questions will not be answered. Use at your own risk.

## Architecture

ProGearSDK uses a three-layer architecture:

```
┌───────────────────────────────────────────────────────┐
│                      Your Game                        │
├───────────────────────────────────────────────────────┤
│               SDK (libprogearsdk.a)                   │
│   Scenes, Actors, Cameras, Physics, UI, Lighting      │
├───────────────────────────────────────────────────────┤
│                 HAL (libneogeo.a)                     │
│   Sprites, Palettes, Input, Audio, Fix Layer, Color   │
├───────────────────────────────────────────────────────┤
│              Core (libneogeo_core.a)                  │
│   Types, Fixed-Point Math, Vectors, Arena Allocator   │
├───────────────────────────────────────────────────────┤
│                   NeoGeo Hardware                     │
│   68000 CPU, VRAM, Palette RAM, Z80 Sound CPU         │
└───────────────────────────────────────────────────────┘
```

- **[Core](core/)** - Foundation library with types, fixed-point math, and memory utilities. No hardware dependencies.
- **[HAL](hal/)** - Hardware Abstraction Layer providing direct access to NeoGeo hardware. Includes all runtime components (startup code, linker script, Z80 driver) needed to build complete applications.
- **[ProGear](progear/)** - High-level game engine with scenes, actors, cameras, and more. Builds on top of Core and HAL.

## Quick Start

```c
#include <progear.h>
#include <progear_assets.h>

int main(void) {
    NGEngineInit();

    NGActorHandle player = NGActorCreate(&NGVisualAsset_player);
    NGActorAddToScene(player, FIX(160), FIX(112), 0);

    for (;;) {
        NGEngineFrameStart();

        if (NGInputHeld(NG_PLAYER_1, NG_BTN_LEFT))  NGActorMove(player, FIX(-2), 0);
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_RIGHT)) NGActorMove(player, FIX(2), 0);

        NGEngineFrameEnd();
    }
}
```

## What Is in It

- **Actors** with trimmed animation frames, hit boxes, heights above the ground and shadows,
  up to 128 at a time
- **Cameras** that follow, shake and zoom, over tile maps from [Tiled](https://www.mapeditor.org)
  and parallax layers
- **Light at a place**: lamps, fires and headlights that shade characters from the right side and
  shine on the pavement, by working out new palettes in the time that a frame has left
- **Backgrounds with hundreds of colors**, by giving each 16x16 tile the best of many palettes,
  and as many again for the next level: one call loads its colors
- **Raster effects**: gradients, waves, floors in perspective
- **Physics, pools, combat, menus, gauges, dialog boxes, large text**
- **Sound**: sequenced FM songs of a few KB, streamed music, sound effects with priorities
- **Arcade and home**: coins, soft DIPs, attract mode, memory cards
- **A frame in advance**: with one setting the engine works ahead, so that a frame that takes
  too long is not seen

[ProGear](progear/) shows each of them in a few lines of code.

## Building

```bash
make              # Build everything (Core + HAL + SDK + demos)
make core         # Build Core only (core/build/libneogeo_core.a)
make hal          # Build Core + HAL (hal/build/libneogeo.a)
make progear      # Build Core + HAL + ProGear (progear/build/libprogearsdk.a)
make showcase     # Build the showcase demo
make tidebreaker  # Build Tidebreaker, a small game that uses everything at once
make docs         # Generate API documentation (requires Doxygen)
make check        # Formatting, static analysis and host unit tests
make test-rom     # Run test cartridges and the demos in headless MAME

make clean && make mame NG_DEBUG=1   # Debug build of a game: log, assertions, crash screen
```

A game's `Makefile` only needs a name and the path to the SDK. The build rules are
in [`mk/game.mk`](mk/game.mk), which lists every setting and target:

```make
GAME_NAME = mygame

SDK_PATH = ../../progear
include $(SDK_PATH)/progear.mk
include $(SDK_ROOT)/mk/game.mk
```

A game in a repository of its own can have the SDK as a submodule. With
`git submodule add https://github.com/manicakes/ProGearSDK.git sdk` the path is `sdk/progear`.

### Running Demos

```bash
cd demos/tidebreaker   # Or showcase, with a scene for every feature
make mame              # Build and run in MAME emulator
```

If you have the official NeoGeo BIOS (`neogeo.zip`), put it in `bios/` at the top of this
repository, or name its directory with `NEOGEO_BIOS_PATH`. Without it, `make mame` runs with the
SDK's own system ROM, which is built from source. MAME then says that some ROMs are incorrect:
press any key. A coin is 5 on the keyboard, and start is 1.

Real TVs cut off the edges of the picture. `make mame TV=1` hides what is usually missing, see
`ng_hardware.h` in the [HAL README](hal/README.md).

The SDK's own takes coins, knows free play, and keeps save data, and all ROM tests run on it. It has no logo, no
menus and no clock that runs, see [`hal/bios/bios.s`](hal/bios/bios.s). Try a game with the
official BIOS too before you release it.

## Project Structure

```
ProGearSDK/
├── core/             # Foundation Library
│   ├── include/      # Core headers (ng_types.h, ng_math.h, ng_arena.h)
│   └── src/          # Core implementation
├── hal/              # Hardware Abstraction Layer
│   ├── include/      # HAL headers (ng_*.h)
│   ├── src/          # HAL implementation
│   ├── startup/      # 68000 startup code (crt0.s)
│   ├── z80/          # Z80 audio driver
│   ├── bios/         # A small system ROM, for MAME without neogeo.zip
│   └── rom/          # ROM support files (linker script, sfix)
├── progear/          # Game Engine SDK
│   ├── include/      # SDK headers
│   └── src/          # SDK implementation
├── demos/
│   ├── tidebreaker/  # Everything at once: a small action game in one scene
│   ├── showcase/     # Feature demonstration, one scene per topic
│   ├── template/     # Starter template
│   └── hal-template/ # Starter template without the engine
├── mk/               # Shared build rules
├── tests/            # Host unit tests, and test cartridges in rom/
└── tools/            # Asset pipeline and cartridge packer
```

## Requirements

- **m68k-elf-gcc** - 68000 cross-compiler. A Linux-targeted compiler such as
  `m68k-linux-gnu-gcc` will not do: it emits misaligned accesses that a 68000
  cannot execute, and the build refuses it.
- **SDCC** - Z80 assembler (sdasz80)
- **Python 3.8+** with Pillow, PyYAML
- **MAME** - to run games and the ROM tests (optional)
- **clang-format 18+** and **cppcheck** - for `make check` (optional)

### macOS

```bash
brew install m68k-elf-gcc m68k-elf-binutils sdcc mame
pip install -r requirements.txt
```

### Linux

On Ubuntu, the way the [CI](.github/workflows/ci.yml) does it. The compiler comes from
[Homebrew](https://brew.sh), which works on Linux too:

```bash
sudo apt-get install sdcc mame
brew install m68k-elf-gcc
pip install -r requirements.txt
```

## Hardware Reference

| Component | Specification |
|-----------|---------------|
| CPU | Motorola 68000 @ 12 MHz (no FPU) |
| Resolution | 320x224 pixels, of which a TV shows the inner 272x208 for sure |
| Sprites | 381 total, 96 per scanline |
| Palettes | 256 palettes × 16 colors |

## Resources

- [NeoGeo Development Wiki](https://wiki.neogeodev.org)
- [68000 Programmer's Reference](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf)

## License

MIT License
