# ProGearSDK Showcase

A comprehensive demonstration application showcasing ProGearSDK features for NeoGeo development.

## Building

```bash
make          # Build ROM files (automatically builds SDK library first)
make mame     # Build and run in MAME
make clean    # Clean build artifacts
```

### Code Quality

```bash
make check        # Check demo code formatting and lint
```

## Running in MAME

`make mame` works without a NeoGeo BIOS file: the SDK has a small system ROM of its own. To use
the official one, put `neogeo.zip` in `bios/` at the top of the SDK, or name its directory:

```bash
make mame NEOGEO_BIOS_PATH=~/roms
```

## Controls

- **D-Pad**: Scene-specific controls
- **Start**: Open/close menu
- **A**: Confirm menu selection
- **B**: Cancel/close menu

## Demo Scenes

Pick one in the menu that **Start** opens. The menu of each scene has its own settings
as well.

| Scene | Shows |
|---|---|
| Ball Demo | Actors with physics, a layered background, day and night with lightning, music |
| Scroll Demo | Three background layers at different depths, zoom |
| Blank Scene | The least a scene needs, a place to start |
| Tilemap Demo | A level from Tiled with walls and jumps, lit from several directions |
| MVS Features | DIP switches, coins, credits, the clock |
| Raster Effects | A gradient sky, water, scanlines, heat haze, rain, with `raster.h` |
| Brawler | Waves of enemies from pools, frame data with hit boxes, depth, special moves |
| Copper 3D Road | A road, a water mirror and a tunnel, with register writes at chosen lines (`ng_copper.h`) |
| Dynamic Lighting | Reliefs shaded by moving lights, a backdrop with some 330 colors |
| Skeletal Boss | A machine of jointed parts, arms that reach for a point, a swinging tail |
| Super-Scaler 3D | A flight through a canyon of sprites placed in 3D |
| Beat Visualizer | A sequenced song, a scene that moves with it, and a filter for its sound |
| HUD and Text | Life bars, counters, dialog boxes, large text |
| Transitions | Covering the screen and showing it again: 13 wipes, 3 kinds of tiles, any color |

## Project Structure

```
showcase/
├── src/
│   ├── main.c        # Entry point, registers the scenes
│   ├── demo_ids.h    # A number for each scene
│   ├── scenemenu.c   # Entries of the menu that all scenes share
│   └── */            # One directory per scene
├── assets/           # Graphics and audio assets
├── assets.yaml       # Asset definitions for progear_assets.py
└── Makefile
```

## Credits

### Music

"Destruction Bringer (Free)" - Composed by One Man Symphony - https://onemansymphony.bandcamp.com

Licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

## License

This demo is part of ProGearSDK and is released under the MIT License.
