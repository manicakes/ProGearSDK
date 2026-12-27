# Tidebreaker

A small action game that uses everything ProGearSDK has at once, in a single scene: a
train crosses the sea in the evening, drones attack it, a storm comes up, and out of the
water rises the Leviathan.

![The title, a fight in the evening, the Leviathan, the morning after](screenshots.png)

The [showcase](../showcase/) has a scene for each feature. This is what they look like
together, at one frame budget.

## Building

```bash
make          # Build ROM files (automatically builds the SDK library first)
make mame     # Build and run in MAME
make check    # Check formatting, and lint
```

`make mame` uses your NeoGeo BIOS file, `neogeo.zip`, if it is in `bios/` at the top of the SDK or
in the directory named by `NEOGEO_BIOS_PATH`. Without one it runs with the SDK's own.

## Controls

| Input | Does |
|---|---|
| Left, right | Run |
| A | Shoot. Hold and let go for a charged shot that goes through its targets |
| B | Jump, and once more in the air |
| C, or twice forward | Dash. Nothing hurts you meanwhile, and crates fly |
| D | Tide break, when the gauge is full. Hits fill it |
| Start | Menu: sky, rain, call the boss at once, profiler, restart |

The title plays by itself. On an arcade board, insert a coin first. The soft DIPs in the
service menu set how much life you have and the difficulty.

## What to look at

| On screen | How |
|---|---|
| Sky in 15 bands of color, from sunset to storm and back to dawn | `NGRasterAddBackdrop`, blended a few steps per frame |
| Sea in perspective, faster towards the viewer | One picture, `NGRasterAddShift` |
| Time of day for everything on screen | Lighting presets baked by the asset pipeline, `NGLightingPushPreset` |
| Lightning, flashes, the dark before a tide break | Lighting layers over the preset |
| Clouds and city in two layers each, sun and moon | `NGParallax`. For the boss, the city sinks into the sea |
| Train with gaps, containers | `NGTilemap`, with a map of its own for collisions |
| The camera steps back for the boss | Hardware shrinking, `NGCameraSetTargetScale` |
| The Leviathan | A head, seven links and a tail that is pulled along, 16 directions each |
| Shots, fire and lightning shine on it | `dynlight.h` works out its palette from surface directions |
| Fire, explosions, rings, drones, shots | `NGPool`: actors that are created once and then reused |
| Sparks | `NGSpriteBatchPush`, no actor at all |
| Rain | Eight tall graphics with a repeating picture, `NG_GRAPHIC_TILE_REPEAT` |
| Scarf | A `NGVerletChain`, drawn with the sprite batch |
| Crates that fall, slide and are kicked | `NGPhysWorld`, with the train as its ground |
| Player | Animations with trimmed frames, hit boxes from `assets.yaml`, buffered input, motions |
| Gauges, score, portraits, dialogs | Fix layer: `NGGauge`, `NGCounter`, `NGTextBox`, a font of its own |
| Large letters | `NGSpriteText`, moved by springs |
| Neon signs of the city | Colors that change with the beat of the song, `NGAudioPollBeat` |
| Music | Two sequenced FM songs. Sounds have priorities, and music steps back for loud ones |
| Coins, continue, high score | `ng_arcade.h`, `ng_save.h` |

## The budget

The profiler in the menu shows where the time of a frame goes. The waves of drones run at
60 frames per second most of the time, and about one frame in fourteen comes late, when a lot
blows up at once. The boss is meant to show where the limit is: a neck of large sprites in
front of the whole scene, lit in real time, with fire, rain and a dozen shots. There, more
than a quarter of the frames come late, which looks like the slowdown of a busy arcade
game.

These are the things that keep it that fast:

- Work that nobody can see at 60 Hz happens in every other frame, and the two halves do
  not fall on the same frame. The boss moves its neck in one, the scarf swings in the other.
- Each layer has a fixed share of the sprites, see `NGGraphicSetBands` in `main.c`.
- Shots compare distances first. Only near ones ask `NGActorOverlap`.

## Source

```
tidebreaker/
├── src/
│   ├── main.c       # The course of the game, from the title to the ending, and the menu
│   ├── world.c      # Sky, clouds, city, sea, train, weather, camera
│   ├── hero.c       # The player
│   ├── foes.c       # Drones, their shots, crates and pickups
│   ├── boss.c       # The Leviathan
│   ├── effects.c    # Explosions, sparks, splashes, rings
│   └── game_hud.c   # Gauges, score, dialogs, large text
├── art/             # Scripts that draw all pictures and synthesize all sounds
├── assets/          # What they wrote, the songs, and the train's tile maps
└── assets.yaml      # Asset definitions
```

## The art

Nothing in this demo was drawn by hand or recorded, scripts made it all. `art/render.py`
ray marches small 3D models. A pixel takes the material that most of its samples hit and
one step of that material's color ramp, and an outline goes around the figure. So sprites
have hard edges and few colors, without dithering or smoothing. `art/scenery.py` grows the clouds, city and sea, and `art/sound.py`
makes the sounds from sine waves and noise. To change something:

```bash
pip install numpy numba pillow pyyaml
python3 art/make_art.py          # Everything, in about a minute
python3 art/make_art.py hero     # One module
```
