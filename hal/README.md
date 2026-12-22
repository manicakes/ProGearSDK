# NeoGeo HAL (Hardware Abstraction Layer)

Low-level hardware access library for NeoGeo development.

The HAL provides direct access to NeoGeo hardware through a clean C API. It handles the details of VRAM layout, sprite control blocks, palette RAM, and hardware registers so you can focus on your game logic.

The HAL depends on the [Core library](../core/) for foundational types, math, and memory utilities. The HAL includes everything needed to build a complete NeoGeo application without the SDK game engine.

## Building

```bash
make              # Build libneogeo.a and crt0.o
make clean        # Remove build artifacts
make format       # Auto-format source files
make lint         # Run static analysis
```

Output:
- `build/libneogeo.a` - HAL library
- `build/crt0.o` - Startup code (link with your application)

## Structure

```
hal/
├── include/      # Public headers (ng_*.h)
├── src/          # HAL implementation
├── startup/      # 68000 startup code (crt0.s)
├── z80/          # Z80 audio driver
├── rom/          # ROM support files
│   ├── link.ld   # Linker script
│   ├── sfix.bin  # System fix layer font
│   └── eyecatcher-*.bin  # Boot logo
└── hal.mk        # Makefile include for apps
```

## Usage

Include the master header to access all HAL functionality:

```c
#include <neogeo_hal.h>
```

Or include individual modules as needed:

```c
#include <ng_sprite.h>
#include <ng_palette.h>
```

## Building HAL-Only Applications

For applications that don't need the SDK game engine, include `hal.mk` in your Makefile:

```makefile
HAL_PATH = path/to/hal
include $(HAL_PATH)/hal.mk

# Your application
CFLAGS = $(HAL_CFLAGS) -Isrc
LDFLAGS = $(HAL_LDFLAGS)

my_app.elf: main.o $(HAL_LIB) $(HAL_CRT0)
	$(CC) $(CFLAGS) $(LDFLAGS) $(HAL_CRT0) main.o $(HAL_LIB) -lgcc -o $@
```

The `hal.mk` provides:
- `HAL_LIB` - Path to libneogeo.a
- `HAL_CRT0` - Path to crt0.o (startup code)
- `HAL_LINKER_SCRIPT` - Path to link.ld
- `HAL_SFIX` - Path to sfix.bin (S-ROM data)
- `HAL_Z80_DRIVER` - Path to Z80 audio driver source
- `HAL_CFLAGS` - Compiler flags for 68000
- `HAL_LDFLAGS` - Linker flags

## Modules

> **Note:** Foundation modules (`ng_types.h`, `ng_math.h`, `ng_arena.h`) have moved to the [Core library](../core/). They are still accessible via `neogeo_hal.h` which includes Core automatically.

### ng_hardware.h - Hardware Access

Direct access to NeoGeo hardware registers and memory.

```c
// Hardware registers
REG_VRAMADDR     // VRAM address register
REG_VRAMRW       // VRAM read/write
REG_SWPROM       // Switch to ROM bank

// VRAM access macros
VRAM_WRITE(addr, val)
VRAM_READ(addr)

// Wait for vertical blank
NGWaitVBlank()
```

### ng_color.h - Color Manipulation

NeoGeo uses 16-bit colors in a specific format (Dark bit + 5-bit RGB).

```c
// Create colors
NGColor color = NG_RGB(31, 16, 0);  // Orange (5-bit components)

// Predefined colors
NG_COLOR_BLACK, NG_COLOR_WHITE
NG_COLOR_RED, NG_COLOR_GREEN, NG_COLOR_BLUE
NG_COLOR_DARK_BLUE, NG_COLOR_DARK_RED, ...

// Color manipulation
NGColorBlend(a, b, ratio)               // Interpolate between colors
NGColorAdjustBrightness(c, amount)      // -31 (darken) to +31 (lighten)
```

### ng_palette.h - Palette Management

The NeoGeo has 256 palettes of 16 colors each in Palette RAM.

```c
// Set individual color
NGPalSetColor(palette, index, color)

// Load entire palette (16 colors)
NGPalSet(palette, colors)

// Set backdrop color (color 0 of palette 0)
NGPalSetBackdrop(color)

// Palette effects
NGPalFadeToColor(palette, target, amount)  // 0=no change, 31=target color
```

### ng_sprite.h - Sprite Hardware

Direct control over NeoGeo's sprite hardware via Sprite Control Blocks (SCB).

```c
// Sprite attributes
NGSprSetTile(sprite, tile)      // Set tile number
NGSprSetPalette(sprite, pal)    // Set palette
NGSprSetPos(sprite, x, y)       // Set screen position
NGSprSetSize(sprite, h, sticky) // Set height and chain mode
NGSprSetZoom(sprite, x, y)      // Set zoom (0-16)
NGSprSetFlip(sprite, h, v)      // Set flip flags

// Batch operations
NGSprHide(sprite)               // Make sprite invisible
NGSprShow(sprite)               // Make sprite visible
```

### ng_fix.h - Fix Layer (Text)

The fix layer is a 40x32 tile layer that renders above all sprites, perfect for UI and text.

```c
// Print text
NGFixPrint(x, y, palette, "Hello World")
NGFixPrintf(x, y, palette, "Score: %d", score)

// Clear regions
NGFixClear(x, y, width, height)
NGFixClearAll()

// Individual tiles
NGFixSetTile(x, y, tile, palette)
```

### ng_input.h - Controller Input

Read controller state with edge detection for button presses.

```c
// Update input state (call once per frame)
NGInputUpdate()

// Check button state
NGInputHeld(NG_PLAYER_1, NG_BTN_A)     // Button currently down
NGInputPressed(NG_PLAYER_1, NG_BTN_A)  // Button just pressed
NGInputReleased(NG_PLAYER_1, NG_BTN_A) // Button just released

// Button constants
NG_BTN_UP, NG_BTN_DOWN, NG_BTN_LEFT, NG_BTN_RIGHT
NG_BTN_A, NG_BTN_B, NG_BTN_C, NG_BTN_D
NG_BTN_START, NG_BTN_SELECT

// Player constants
NG_PLAYER_1, NG_PLAYER_2
```

### ng_audio.h - Sound System

Sound effects, streamed music and sequenced songs. Commands are queued and sent
while the program waits for VBlank, so none of these calls waits for the Z80.

```c
// Sound effects (ADPCM-A, 6 channels, less those that a song uses for drums)
NGSfxPlay(sfx_index)
NGSfxPlayPan(sfx_index, NG_PAN_LEFT)  // NG_PAN_LEFT, NG_PAN_CENTER, NG_PAN_RIGHT
NGSfxPlayPriority(sfx_index, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH)
NGSfxStopChannel(channel)
NGSfxStopAll()
NGSfxIsPlaying()

// Streamed music (ADPCM-B) and sequenced songs (FM, SSG and drums)
NGMusicPlay(music_index)
NGMusicPlayOneShot(music_index)
NGSongPlay(song_index)
NGMusicStop()
NGMusicPause()
NGMusicResume()
NGMusicFadeOut(frames)
NGMusicFadeIn(frames)
NGMusicDuck(volume, frames)   // Lower the music for a while
NGMusicIsPaused()
NGMusicIsPlaying()

// Volume control
NGAudioSetVolume(volume)                // 0-15, everything
NGMusicSetVolume(volume)                // 0-255
NGSfxSetChannelVolume(channel, volume)  // 0-31
```

Without the engine, call `NGAudioFrame()` once per frame if you use `NGMusicDuck()`.

### ng_arcade.h - Coins, Start Buttons and Settings

On an arcade board the system ROM counts coins, takes credits and switches between
games. A program that does nothing about it runs undisturbed. To take part:

```c
NGArcadeSetMode(NG_ARCADE_DEMO)         // Attract mode: a coin restarts main() for the title
NGArcadeIsTitle()                       // A coin is in
NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2)
NGArcadeGetStarted()                    // Players who pressed start and have paid
NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE)
NGArcadeGetCredits(0)
NGArcadeGetCoins()                      // To play a sound for each
NGArcadeEnd()                           // Game over, the same as returning from main()

NGSoftDipGet(NG_SOFT_DIP_DIFFICULTY)    // The operator's settings, see tools/README.md
```

### ng_save.h - Save Data

```c
NG_SAVE_DATA static u32 high_scores[10];
void NGSaveDefaults(void) { ... }       // First values, written by the game

NGSaveCommit()                          // Keep the present values (backup RAM of an MVS)
NGSaveToCard(slot, "MY GAME   STAGE 3") // Memory card, for home consoles
NGSaveFromCard(slot)
```

Set `NEO_NGH` in the Makefile to a number of your own (4 digits). The system ROM
tells games apart by it: two games with the same number share their save data.

`ng_memcard.h` has the memory card routines below this, `ng_bios.h` the system ROM
calls, `ng_system.h` DIP switches and the clock, and `ng_sram.h` raw backup RAM
access for test tools.

## Memory Map

| Address | Size | Description |
|---------|------|-------------|
| 0x000000 | 1MB | P-ROM (program code) |
| 0x100000 | 64KB | Work RAM |
| 0x400000 | 64KB | Palette RAM |
| 0x3C0000 | 64KB | VRAM (via ports) |

## See Also

- [Core Documentation](../core/) - Foundation types, math, and memory
- [ProGear Documentation](../progear/) - High-level game engine
- [NeoGeo Dev Wiki](https://wiki.neogeodev.org) - Hardware details
