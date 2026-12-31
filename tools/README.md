# ProGearSDK Tools

This directory contains Python tools for building NeoGeo ROMs. A game's `Makefile` runs them,
see [`mk/game.mk`](../mk/game.mk). So most of what follows is about the files that you write:

- [assets.yaml](#assetsyaml-format): pictures, animations, sounds, levels
- [Characters with frames of different sizes](#characters-with-frames-of-different-sizes)
- [Hit boxes](#hit-boxes)
- [Backgrounds with hundreds of colors](#backgrounds-with-hundreds-of-colors)
- [Normal maps](#normal-maps)
- [Songs](#songs)
- [The fix layer](#fonts-pictures-and-gauges-for-the-fix-layer)
- [Title and soft DIPs](#title-and-soft-dips), [more than 1 MB](#games-with-more-than-1-mb-of-program-rom)
- [Levels with colors of their own](#levels), [tilemaps](#terrain-workflow)

## Main Tools

### progear_assets.py

The primary asset pipeline tool. Processes `assets.yaml` to generate:
- **C-ROM** (sprite graphics in NeoGeo tile format)
- **S-ROM** tiles (your own fonts and pictures for the fix layer)
- **V-ROM** (ADPCM audio samples)
- **C header** with asset definitions for the SDK, and a C file with the data

```bash
# Usage
python3 tools/progear_assets.py assets.yaml -o build/

# Or via Makefile
make
```

See the [assets.yaml format](#assetsyaml-format) section below.

### ngsong.py

Turns [songs](#songs) into data for the sound driver. With `--report` it prints the length of a
song and the size of each track:

```bash
python3 tools/ngsong.py assets/stage1.yaml -o /tmp/songs.bin --sfx-header build/gen/progear_assets.h --report
```

### neo_cart.py and neo_rom.py

`neo_cart.py` makes cartridge ROMs from what the compiler and the other tools wrote, a zip of
them, and the files that MAME needs. It checks every ROM against the limits of the hardware, and
nothing is ever cut to size. `neo_rom.py` packs the same ROMs into a `.neo` file for flash
cartridges (`make neo`).

### genfont.py

Letters as ASCII art, 8x8 pixels each, for the printable ASCII characters (0x20-0x7F).
Other scripts make fonts from them: `gen_big_font.py` the large letters of the showcase, and
`art/lettering.py` in Tidebreaker a font for the fix layer.

The system font in `hal/rom/sfix.bin` is a file of its own, not made by this script. To use
another font, add it to `fix_tiles` in `assets.yaml` and call `NGTextSetFont()`.

```bash
# An S-ROM with these letters and nothing else
python3 tools/genfont.py font.bin
```

## Internal/Debug Tools

These tools are used for development and testing:

| Tool | Purpose |
|------|---------|
| `generate_sfix.py` | Alternative S-ROM generator using bitmap font data |
| `gen_solid_tile.py` | Creates solid color test tiles for C-ROM debugging |
| `gen_test_sprite.py` | Creates test sprite sheets for pipeline testing |
| `gen_hud_tiles.py` | Draws the gauge and the frame that the engine brings along |
| `gen_transitions.py` | Draws the tiles of `transition.h` and works out the order of its wipes |
| `gen_drums.py` | Synthesizes a small drum kit for songs |
| `gen_ball.py`, `gen_big_font.py`, `gen_demo_sprites.py`, `gen_fighter.py`, `gen_phase4_assets.py` | Art of the showcase |
| `srom_utils.py` | Used by the scripts for the fix layer |
| `log.lua` | Prints `NG_LOG()` messages when MAME runs a debug build |

## assets.yaml Format

```yaml
# Optional: Define named palettes for sharing between assets
palettes:
  player_colors:
    source: assets/player.png    # Extract from image
  ui_colors:
    colors: [0x8000, 0xFFFF, ...] # Manual 16-color array (NeoGeo format)
    index: 200                   # Optional: a certain palette, 16 to 255
  floor_colors: { reserve: 22 }  # So many that the game fills by itself, from NGPAL_FLOOR_COLORS on

# Visual assets (sprites)
visual_assets:
  # Simple static image
  - name: background
    source: assets/bg.png

  # Animated sprite
  - name: player
    source: assets/player.png
    frame_size: [32, 32]           # Width x height of each frame
    palette: player_colors         # Optional: use named palette
    animations:
      idle: { frames: [0], speed: 1, loop: true }
      walk: { frames: [0-3], speed: 4, loop: true }     # 4/60 of a second for each frame
      jump: { frames: [4, 5], speed: 2, loop: false }
      breathe: { frames: [0-3], ping_pong: true }       # 0 1 2 3 2 1
      punch: { frames: [6-9], durations: [2, 3, 8, 5], loop: false }  # Each has its own time
      hurt: { frame: 10 }

# Sound effects (ADPCM-A: 18.5kHz mono, up to 6 simultaneous)
sound_effects:
  - name: jump
    source: assets/jump.wav
  - name: explosion
    source: assets/boom.wav

# Music tracks (ADPCM-B: variable rate, 1 channel)
music:
  - name: level1_music
    source: assets/level1.wav
    sample_rate: 22050  # Optional, default 22050
                        # NGMusicPlay() repeats it, NGMusicPlayOneShot() does not

# Songs (FM, SSG and drums), also named in SONG_YAML in the Makefile
songs:
  - name: stage1
    source: assets/stage1.yaml

# Terrain (from Tiled TMX files)
tilemaps:
  - name: level1
    source: assets/level1.tmx    # Tiled TMX file
    layer: "Ground"              # Layer name in Tiled
    tileset: tiles_simple        # Visual asset for tileset graphics
    default_palette: day_colors  # Optional, by name or number. Default is that of the tileset
    tileset_palettes:            # Optional: other palettes for some of the tiles
      - { tiles: [32, 47], palette: water }  # 32 to 47
    collision:                   # Optional: tile numbers, instead of the properties in Tiled
      solid: [0, 1, 2]           # Also slope_l, slope_r, hazard, trigger, ladder
      platform: [5]

# Lighting presets (pre-baked palette variants for zero-CPU transitions)
# Use for ambient effects that need smooth fades (day/night, weather)
# For quick overlays like menu dimming, use the runtime layer system instead
lighting_presets:
  night:
    brightness: 0.65             # 0.0-2.0, default 1.0
    tint: [-8, -5, 12]           # RGB shift (-31 to +31 each)
    saturation: 1.0              # 0.0-1.0, default 1.0
    fade_steps: 16               # Interpolation steps for smooth fades
```

Pre-baked presets are automatically initialized by `NGEngineInit()`.

These settings work for every visual asset. The width and height of a picture or frame are
multiples of 16.

| Setting | Does |
|---|---|
| `source` | The picture, PNG with transparency |
| `frame_size` | Size of a frame in a sheet of them. Without it, the picture is one frame |
| `animations` | Names for sequences of frames, see above |
| `palette` | A named palette, or a number. Without it, the tool makes one of the most frequent 15 colors |
| `trim` | [Leave out empty borders](#characters-with-frames-of-different-sizes) |
| `boxes` | [Hit boxes](#hit-boxes) |
| `mode` | `highcolor` for [hundreds of colors](#backgrounds-with-hundreds-of-colors), `lit` for [backgrounds that lights shine on](#backgrounds-that-lights-shine-on), `normal_lit` for [normal maps](#normal-maps) |
| `auto_anim: 4` or `8` | The video chip shows the 4 or 8 frames in turn by itself, all at the same speed, for water and flames. `NGAutoAnimSetSpeed()` sets that. It costs no time at all |
| `dedup: false` | Keep equal tiles twice. Normally, equal and mirrored tiles are stored once |
| `bank` | [A ROM bank for its map](#games-with-more-than-1-mb-of-program-rom) |

`trim` works with neither `auto_anim` nor the modes.

### Characters With Frames of Different Sizes

Draw all frames of a character in cells of the same size, large enough for the widest
pose, and set `trim: true`:

```yaml
visual_assets:
  - name: hero
    source: assets/hero.png
    frame_size: [160, 128]
    trim: true
```

The tool then leaves out the empty border of each frame. A standing pose takes only the
sprites, the VBlank time and the ROM for what you see of it, while anchors, flips and
collision boxes work as if the frames were whole. A trimmed frame can be 192 pixels
wide and 256 high.

### Hit Boxes

```yaml
visual_assets:
  - name: hero
    source: assets/hero.png
    frame_size: [64, 80]
    boxes:
      default:                          # In every frame
        hurt: auto                      # Around what is visible of the frame
        body: [20, 10, 24, 70]          # x, y, width, height, from the top left of the frame
      frames:                           # Instead of those, in some
        7: { hit: [40, 20, 22, 12] }
        8: { hit: [[40, 20, 22, 12], [30, 50, 20, 10]], hurt: none }
```

The kinds are `body`, `hurt`, `hit`, `guard`, `trigger` and, for anything else, `user1`, `user2`
and `user3`. `NGCombatStrike()` compares the `hit` boxes of one actor
with the `hurt` boxes of another, `NGActorOverlap()` any two kinds. `NGDebugDrawBoxes()` shows
them in the game.

### Backgrounds With Hundreds of Colors

A tile has 15 colors, but every tile can have another palette:

```yaml
visual_assets:
  - name: street
    source: assets/street.png           # Any number of colors
    mode: highcolor
    max_palettes: 24                    # Up to 128, default 8
    dither: false                       # Default true: mixes colors in a 4x4 pattern
```

The tool looks for that many palettes, and for the one that suits each 16x16 tile best. It goes
by what the video chip shows, whose dark steps are larger than its bright ones. So a picture can
have hundreds of colors, and in the game it costs no more time than any other.

All assets share the 240 palettes for sprites, so give most of them to the picture that covers
most of the screen. `NGPalAlloc()` returns 0 when no palette is left for the game itself. Pixel
art that is drawn for this looks better without dithering.

### Backgrounds That Lights Shine On

With `mode: lit`, lamps, sparks and headlights can light each place of a wall or a floor for
itself (`NGLitCreatePicture()`):

```yaml
visual_assets:
  - name: station
    source: assets/station.png          # Drawn as if it were bright there
    mode: lit
    zones: 22                           # Default 22, enough to fill the screen
    bands: [2, 2, 3]                    # Rows of tiles, from the top. Default: 2 in each
```

A place is 16 pixels wide and as high as its band, and has 15 colors of its own, so the picture
can have hundreds of them. The picture takes `zones` palettes for each band, 66 in this example,
however wide it is. When the camera moves, a place that leaves the screen hands its palette to the
one that enters, so there have to be more zones than the camera shows columns, which are 21 at
most without zoom.

More bands make round patches of light, but each needs palettes and time. Put the edges of bands
where the picture has an edge anyway: under a ceiling, or where a wall ends. A layer that repeats
needs a width that is a multiple of `zones` columns.

Colors that are almost gray turn into stripes of green and purple in weak light, because the
console has so few dark colors. Pure gray stays gray.

### Normal Maps

A normal map says for each pixel of a picture in which direction the surface faces, as in 3D
games. With one, `dynlight.h` and `lit.h` can shade the picture from the side where a light is:

```yaml
visual_assets:
  - name: statue
    source: assets/statue.png
    normal_map: assets/statue_normal.png    # Same size
    mode: normal_lit
    specular: 0                             # Highlights, 0 to 31, default 16. 0 takes half the time
    palette_slots: 1                        # So many palettes in a row, up to 64
```

In the normal map, more red means that the surface faces right, more green down, and more blue
towards the viewer. That is how DirectX has it. In a map for OpenGL green is up, so invert it.

The tool divides the picture into 15 groups of pixels with a similar color and direction, one for
each color of the palette. The result is `NGDynLightMat_statue`:

```c
NGLitHandle light = NGLitCreate(&world, &NGDynLightMat_statue, NGPAL_STATUE);
```

Several statues in different light need a palette each. Reserve them with `palette_slots: 3`, and
give each actor one of `NGPAL_STATUE` to `NGPAL_STATUE + 2`. A tile set gets as many as its map
has zones, see `NGTilemapSetZonePalettes()`.

### Songs

A song is notes instead of a recording: a few KB in the Z80 ROM, however long it is, while
streamed music takes 11 KB of the V-ROM per second. Name it in `assets.yaml` and, in the same
order, in the Makefile:

```make
SONG_YAML = assets/stage1.yaml assets/boss.yaml
```

```yaml
# assets/stage1.yaml
name: stage1
tempo: 148
ticks_per_beat: 24                      # A sixteenth note is 6 ticks

instruments:                            # FM: four operators, numbers as in the YM2610 manual
  bass:
    alg: 4                              # How the operators are connected, 0 to 7
    fb: 5                               # Feedback of the first one, 0 to 7
    ops:
      - { mul: 1, tl: 26, ar: 31, dr: 12, sr: 4, sl: 4, rr: 9 }
      - { mul: 1, tl: 0,  ar: 31, dr: 10, sr: 5, sl: 2, rr: 9 }
      - { mul: 2, tl: 34, ar: 31, dr: 14, sr: 5, sl: 4, rr: 9 }
      - { mul: 1, tl: 0,  ar: 31, dr: 11, sr: 4, sl: 2, rr: 9 }

drums:                                  # Letters for names from sound_effects in assets.yaml
  k: kick
  s: snare

tracks:                                 # All have to be equally long
  - { channel: fm0, instrument: bass, octave: 2, volume: 18, pan: center, mml: "[e8 e16 e16 g8 a8]4" }
  - { channel: ssg0, mode: tone, volume: 10, mml: "[e4 g4]4" }
  - { channel: drum0, volume: 28, mml: "[k8 r8 s8 k8]4" }
```

| Channels | Play | Volume |
|---|---|---|
| `fm0` to `fm3` | An instrument | 0 is the loudest, 127 is silent |
| `ssg0` to `ssg2` | A square wave, or `mode: noise` or `both` | 0 to 15, which is the loudest |
| `drum0` to `drum5` | Samples. Sound effects do not use these channels meanwhile | 0 to 31, which is the loudest |

The notes are MML:

| MML | Means |
|---|---|
| `c d e f g a b`, `f+`, `b-` | Notes, sharp, flat. In a drum track the letters from `drums` |
| `c8`, `c4.` | An eighth, a dotted quarter. Without a number the length from `l` |
| `r` | Rest |
| `l8` | Length of notes without a number |
| `o3`, `>`, `<` | Octave, one up, one down |
| `&8` | The note before goes on for another eighth |
| `[ ... ]4` | Four times |
| `v20`, `@1`, `pl` `pc` `pr` | Volume, instrument by number, left, center, right |
| <code>&#124;</code> | Nothing. To see where a bar ends |

`NGSongPlay(NGSONG_STAGE1)` starts it. Songs repeat until they are stopped. There is room for 16 songs
with 32 different instruments between them.

### Fonts, Pictures and Gauges for the Fix Layer

`fix_tiles:` puts your own 8x8 tiles into the S-ROM. There is room for about 2600.

```yaml
fix_palettes:                       # The fix layer uses palettes 0 to 15
  hud: { source: assets/hud.png }

fix_tiles:
  - name: hud_font
    source: assets/hud_font.png     # 8x8 per character in ASCII order from the space on
    font: true
    palette: hud
  - name: portrait
    source: assets/portrait.png     # Any multiple of 8x8. Without "palette" it gets its own
  - name: life_bar
    source: assets/life_bar.png     # 8x24: a piece of the bar full, just lost, and empty
    gauge: true
    palette: hud
```

In the game:

```c
NGTextSetFont(NGFIX_HUD_FONT);
NGFixDrawImage(2, 4, &NGFixImage_portrait);
NGGaugeSetTiles(&life, NGFIX_LIFE_BAR);
```

With `indexed: true` the colors keep the numbers that they have in the PNG file, for
palettes that the game sets itself.

### Title and Soft DIPs

The `game:` section fills in the settings block of the cartridge header. The
system ROM shows the title in its menus, and lets the operator of an arcade cabinet
change the soft DIPs. Without it the title is `NEO_NAME` from the Makefile.

```yaml
game:
  title: "MY GAME"                                  # Up to 16 characters
  soft_dips:                                        # Names and choices: up to 12
    - { name: "TIME LIMIT", time: "1:30" }          # Up to 2 times, below 30:00
    - { name: "LIVES", count: 3 }                   # One number from 1 to 99
    - { name: "CONTINUES", times: 5 }               # One from 0 ("WITHOUT") to 100 ("INFINITE")
    - { name: "DIFFICULTY", choices: ["EASY", "NORMAL", "HARD"], default: 1 }   # Up to 10
```

Read them with `NGSoftDipGet(NG_SOFT_DIP_TIME_LIMIT)` and so on.

### Games With More Than 1 MB of Program ROM

Only the first megabyte of program ROM is always visible to the 68000. The rest is
switched in 1 MB banks, 0 to 7. The maps of sprites and levels are what grows most in
a big game, so the asset tool can put them there:

```yaml
game:
  map_banks: [0, 1, 2]     # The tool fills these banks with all maps

visual_assets:
  - name: boss
    source: assets/boss.png
    bank: 3                # Or choose the bank of one asset yourself
```

The engine switches banks by itself. Code that reads `asset->tilemap` or a terrain
asset's `tile_data` directly needs `NGBankOpen()` from `ng_bank.h`.

### Levels

Sprites have 240 palettes. A background with hundreds of colors can need 60 of them, so a game
with a few of those would run out. What is never on the screen together can have the same
palettes. Say which visual assets, tilemaps and palettes belong together:

```yaml
levels:
  title: [logo]
  street: [houses, train, taxi]
  docks: [harbor, crane, taxi]     # Something can be in several levels
```

In the game, load a level before you create the first thing of it:

```c
NGLevelLoad(NGLEVEL_DOCKS);
```

- What is in no list belongs to the whole game, like the player and the score.
- A tilemap brings its tileset along, and everything brings the palettes that it uses.
- The first level is loaded from the start. The order of the list is also that of the numbers,
  from 0 to `NGLEVEL_COUNT - 1`, so `NGLevelLoad(stage)` works too.
- Palettes from `NGPalAlloc()` never belong to a level. They stay yours when the level changes.
- `reserve` keeps palettes for the game that change with the level, see
  [the format](#assetsyaml-format).
- The tool prints how many palettes each level has, and how many are left for `NGPalAlloc()`.
  When a level has too many, it names those who take the most.
- With `EXTRA_ASSETS` in the Makefile, each level can have a file of its own, which lists its
  assets and puts them into its level.

Tiles, maps and sounds need nothing like this. All of them fit into the cartridge, and nothing
has to be loaded.

### Terrain Workflow

1. **Create tileset**: Design 16x16 tiles in your image editor, define as a visual asset
2. **Create map in Tiled**: Import tileset, paint your level
3. **Set collision properties**: In Tiled, add Custom Properties to tiles:
   - `solid` (bool) - Blocks movement
   - `platform` (bool) - One-way platform
   - `hazard` (bool) - Damages player
   - `ladder` (bool) - Climbable
4. **Export TMX**: Save in Tiled's native format
5. **Reference in assets.yaml**: Add to `tilemaps` section
6. **Use in code**: `NGTilemapCreate(&NGTilemapAsset_level1)`

## NeoGeo ROM Formats

### C-ROM (Sprites)
- 16x16 pixel tiles, 4 bits per pixel (16 colors)
- Split into C1 (planes 0,2) and C2 (planes 1,3)
- Byte-interleaved in final ROM

### S-ROM (Fix Layer)
- 8x8 pixel tiles, 4 bits per pixel
- Column-based storage with interleaved column pairs
- Used for text and HUD elements

### V-ROM (Audio)
- ADPCM-A: 18.5kHz, 12-bit, up to 6 channels
- ADPCM-B: Variable rate (up to 55.5kHz), 16-bit, 1 channel

## Requirements

- Python 3.8+
- Pillow (`pip install pillow`)
- PyYAML (`pip install pyyaml`)
