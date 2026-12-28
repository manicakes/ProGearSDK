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

Copy [`demos/hal-template`](../demos/hal-template/), a game without the engine. Its
Makefile is all that is needed to build a cartridge:

```makefile
GAME_NAME = mygame

HAL_PATH = path/to/hal
include $(HAL_PATH)/hal.mk
include $(SDK_ROOT)/mk/game.mk
```

If you prefer rules of your own, stop after `hal.mk`. It provides:
- `HAL_LIB`, `CORE_LIB` - Paths to the libraries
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
NGWaitVBlank()                  // Wait for the next frame
NGGetFrameCount()

NG_REG_BACKDROP = color;        // Registers have names

NG_VRAM_DECLARE_BASE();         // VRAM is reached through ports
NG_VRAM_SETUP_FAST(address, 1); // Address and step
NG_VRAM_WRITE_FAST(value);
```

The video chip needs time after each VRAM access. These macros keep the distances
that SNK prescribes.

A TV with a picture tube cuts off the edges of the picture, usually `NG_OVERSCAN_X` (16) pixels at
the left and at the right, and `NG_OVERSCAN_Y` (4) at the top and at the bottom. Fill the whole
screen with the background, and place what has to be read inside of the safe area:

```c
NG_SAFE_LEFT, NG_SAFE_TOP, NG_SAFE_WIDTH, NG_SAFE_HEIGHT    // In pixels: 272x208 from 24, 8
NG_FIX_SAFE_LEFT, NG_FIX_SAFE_RIGHT, NG_FIX_SAFE_WIDTH      // In tiles of the fix layer: 34x26
NG_FIX_SAFE_TOP, NG_FIX_SAFE_BOTTOM, NG_FIX_SAFE_HEIGHT
```

`NGFixLayoutAlign()` and the menus of the engine keep to it. `make mame TV=1` shows a game as on
such a TV, and MAME's menu (Tab, Video Options) has a second view with the safe area.

### ng_vramq.h - VRAM Command Queue

A program that writes to VRAM while the picture is drawn slows itself down and tears
sprites. Queue the writes instead, and upload them in VBlank:

```c
u16 *run = NGVramQRun(NG_SCB4_BASE + first_sprite, 1, count);   // Fill in count words
NGVramQPut(address, value)
NGWaitVBlank()
NGVramQFlush()                  // About 40 lines of time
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
NGPalSetColor(palette, index, color)
NGPalSet(palette, colors)                   // All 16
NGPalSetBackdrop(color)
NGPalFadeToColor(palette, target, amount)   // 0=no change, 31=target color

u8 palette = NGPalAlloc(1);                 // One that no asset uses
NGPalFree(palette, 1)
```

### ng_sprite.h - Sprite Hardware

Direct control over NeoGeo's sprite hardware via Sprite Control Blocks (SCB).

```c
// A sprite is a column of tiles, 16 pixels wide
NGSpriteTileBegin(sprite)
NGSpriteTileWrite(tile, palette, h_flip, v_flip)    // From the top down
NGSpriteTilePadTo32(rows)

NGSpriteXSet(sprite, x)
NGSpriteYSet(sprite, y, height)                     // Height in tiles
NGSpriteShrinkSet(sprite, 1, NG_SPRITE_SHRINK_NONE)
NGSpriteHideRange(first_sprite, count)

// Several columns side by side
NGSpriteSetupGrid(first_sprite, columns, x, y, height, 16, NG_SPRITE_SHRINK_NONE)
```

### ng_copper.h - Changes From Line to Line

A list of register writes, each at a scanline, run by the timer interrupt. With the
engine, use `raster.h` instead.

```c
NGCopperListInit(&list, buffer_a, buffer_b, capacity)
NGCopperBegin(&list, 0, 0)
NGCopperSetBackdrop(&list, color)
NGCopperAdvanceLines(&list, 8)
NGCopperCommit(&list)
```

### ng_fix.h - Fix Layer (Text)

The fix layer is a 40x32 tile layer that renders above all sprites, perfect for UI and text.

```c
// Print text
NGTextPrint(NGFixLayoutXY(x, y), palette, "Hello World")
NGTextPrintf(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), palette, "Score: %d", score)
NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, NG_FIX_SAFE_TOP), palette, "1P")

// Clear regions
NGFixClear(x, y, width, height)
NGFixClearAll()

// Individual tiles, and pictures from assets.yaml
NGFixPut(x, y, tile, palette)
NGFixDrawImage(x, y, &NGFixImage_portrait)
```

### ng_interrupt.h - VBlank and Timer

```c
NGInterruptSetVBlankHandler(handler)    // Called in every VBlank
NGInterruptSetTimerHandler(handler)     // For the timer, which ng_copper.h uses

u16 sr = NGInterruptDisable();          // VRAM has one address register for everybody, so
write_to_vram();                        // no interrupt that uses it may come in between
NGInterruptRestore(sr);
```

### ng_bank.h - Programs Over 1 MB

```c
NG_BANKED_DATA(2) const u8 table[] = { ... };       // Goes into bank 2
u8 previous = NGBankOpen(table, 2);                 // Now it can be read
NGBankClose(previous);
```

The asset tool banks large tile maps by itself, and the engine opens them.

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

// Fighting games
NGInputBufferedPress(NG_PLAYER_1, NG_BTN_A, 6)                  // In the last 6 frames
NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, facing_right, 16) // Quarter circle forward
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
NGArcadeSetCoinSound(NGSFX_COIN)        // Once, at the beginning. The engine plays it
NGArcadeSetMode(NG_ARCADE_DEMO)         // Attract mode: a coin restarts main() for the title
NGArcadeIsTitle()                       // A coin is in
NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2)    // | NG_ARCADE_ONE in a game for one
NGArcadeCanStart()                      // Who has credits: "PRESS START" or "INSERT COIN"?
NGArcadeGetStartTimer()                 // Seconds until the title starts by itself, to be shown
NGArcadeGetStarted()                    // Players who pressed start and have paid
NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE)
NGArcadeGetCredits(0)
NGArcadeDemoSound()                     // Does the operator want to hear the attract mode?
NGArcadeEnd()                           // Game over, the same as returning from main()

NGSoftDipGet(NG_SOFT_DIP_DIFFICULTY)    // The operator's settings, see tools/README.md
```

A coin in the attract mode starts the whole program again, so a sound that began before is cut off.
That is why the coin's sound is not played with `NGSfxPlay()`: the title begins with it. The credits
have to be on the screen as well, for which `hud.h` of the engine has `NGCreditsUpdate()`. Without
the engine, call `NGArcadeUpdate()` once per frame for the sound.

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

### Debug Builds

With `NG_DEBUG=1`, `NG_LOG()` and `NG_ASSERT()` from the Core library work, and errors
lead to a crash screen. See [Core](../core/).

### The System ROM

A cartridge does not run alone: the console starts in its system ROM (BIOS), which calls the game and
takes care of coins, start buttons, saves and memory cards. `bios/bios.s` is a small one for MAME. Games
use it by themselves when there is no `neogeo.zip`, see `mk/game.mk`. `make bios` builds it.

## Memory Map

| Address | Size | Description |
|---------|------|-------------|
| 0x000000 | 1 MB | P-ROM (program code) |
| 0x100000 | 64 KB | Work RAM |
| 0x200000 | 1 MB | The P-ROM bank that is switched in, see `ng_bank.h` |
| 0x3C0000 | 16 bytes | Ports of the video chip, which lead to 68 KB of VRAM |
| 0x400000 | 8 KB | Palette RAM |
| 0x800000 | | Memory card |
| 0xC00000 | 128 KB | System ROM |
| 0xD00000 | 64 KB | Backup RAM (MVS) |

## See Also

- [Core Documentation](../core/) - Foundation types, math, and memory
- [ProGear Documentation](../progear/) - High-level game engine
- [NeoGeo Dev Wiki](https://wiki.neogeodev.org) - Hardware details
