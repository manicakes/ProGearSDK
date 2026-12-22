# ProGearSDK Tools

This directory contains Python tools for building NeoGeo ROMs.

## Main Tools

### progear_assets.py

The primary asset pipeline tool. Processes `assets.yaml` to generate:
- **C-ROM** (sprite graphics in NeoGeo tile format)
- **V-ROM** (ADPCM audio samples)
- **C header** with asset definitions for the SDK

```bash
# Usage
python3 tools/progear_assets.py assets.yaml -o build/

# Or via Makefile
make
```

See the [assets.yaml format](#assetsyaml-format) section below.

### genfont.py

Letters as ASCII art, 8x8 pixels each, for the printable ASCII characters (0x20-0x7F).
Other scripts make fonts from them: `gen_big_font.py` the large letters of the showcase, and
`art/lettering.py` in Tidebreaker and in Rotten Apple fonts for the fix layer.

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

## assets.yaml Format

```yaml
# Optional: Define named palettes for sharing between assets
palettes:
  player_colors:
    source: assets/player.png    # Extract from image
  ui_colors:
    colors: [0x8000, 0xFFFF, ...] # Manual 16-color array (NeoGeo format)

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
      walk: { frames: [0-3], speed: 4, loop: true }
      jump: { frames: [4, 5], speed: 2, loop: false }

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
    loop: true          # Optional, default false

# Terrain (from Tiled TMX files)
tilemaps:
  - name: level1
    source: assets/level1.tmx    # Tiled TMX file
    layer: "Ground"              # Layer name in Tiled
    tileset: tiles_simple        # Visual asset for tileset graphics
    collision_layer: "Collision" # Optional: separate collision layer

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

### Fonts, Pictures and Gauges for the Fix Layer

`fix_tiles:` puts your own 8x8 tiles into the S-ROM. There is room for almost 3000.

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
