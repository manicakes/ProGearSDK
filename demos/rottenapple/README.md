# Rotten Apple

A beat 'em up in the New York of the eighties. Lou is the super of number 418, Ninth
Avenue. The new landlord wants everybody out by tonight and has sent his boys to ask, so
Lou takes out the garbage.

![The title, a critical hit while a train passes, parrying the Landlord, and his piledriver](screenshots.png)

One street with three fights, a boss more than half again as tall as everybody else, and an
ending. It takes about four minutes.

## Building

```bash
make          # Build ROM files (automatically builds the SDK library first)
make mame     # Build and run in MAME
make check    # Check formatting, and lint
```

`make mame` needs your NeoGeo BIOS file, `neogeo.zip`. Put it in `bios/` at the top of the
SDK, or name its directory with `NEOGEO_BIOS_PATH`.

## Controls

| Input | Does |
|---|---|
| Joystick | Walk, also up and down the pavement |
| A | Hit: jab, jab, cross, and an uppercut. With forward, the last one is a kick |
| B | Jump. A in the air is a jump kick |
| C, standing still | Parry |
| C, with a direction | Roll. Hardly anything hurts Lou meanwhile |
| D | Grab |
| A and B | Lariat: hits everybody around, and costs some life |
| Start | Pause |

**Parry.** Press C just before a blow lands. The attacker loses balance, and A is now a
critical hit. A parry that comes too early leaves Lou open. Every blow also fills the blue
bar under a life bar: when it is full, the guard breaks and the critical hit is free. A red
flash over somebody's head means that this attack cannot be parried, only avoided.

**Grips.** Once Lou has somebody:

| Input | Does |
|---|---|
| A | Headbutt, up to three |
| C | Knee |
| Back and A | Suplex |
| Forward and A | Lifts them over his head and throws them |
| B | Spinning piledriver. Joystick steers it, and the landing knocks over who is near |
| D | Swings them around by the feet, into the others, and lets go |

**People on the ground.** Walk up to them. A stomps, D pulls them up again by the feet, and
an A on the way down from a jump is an elbow drop.

All of this works on the Landlord too. He only has to be dazed or on the ground first.

Trash cans break, and may have dinner in them. Who is thrown hits everybody on the way.

## What to look at

| On screen | How |
|---|---|
| Fighters of 100 to 160 pixels. Lou has 106 frames, the others 57 each | Actors with trimmed frames |
| Everybody is lit by the lamp, the burning barrel, headlights and the train | `dynlight.h` works out a palette for each one from the directions of their surfaces |
| The pavement is lit too | `NGTilemapSetZonePalettes`: a palette for each 32 pixels, mixed from tables |
| The camera goes up with a piledriver, and steps back when a fight spreads out | Hardware shrinking, `NGCameraSetScale` every third frame |
| Clouds, skyline, houses, elevated line, train | `NGParallax`. The far ones do not follow the zoom |
| Dusk behind the clouds | `NGRasterAddBackdrop` |
| The train shakes the street: cans hop, pigeons fly up, windows light the fighters | `NGCameraShake` on the beat of the wheels |
| Taxis, vans, people on the other side, steam, neon, a newspaper, a rat | Actors that go around for ever. There are never more than 84 |
| Impacts | Some frames of standstill, a flash of light, and slow motion for the big ones |
| Life bars, dialogs, score | Fix layer: `NGGauge`, `NGCounter`, `NGTextBox`, a font of its own |
| Music | Two sequenced FM songs |

## The budget

With three opponents on the screen, about one frame in ten comes late, in the boss fight a
few less. A line of the picture can show 96 sprites, and when four people stand next to each
other in front of a van, that is where it ends: for some frames a piece of a lamp post or of
the text goes missing.

These are the things that keep it that fast:

- Who is lit changes from frame to frame: one person at a time, and only a few zones of the
  pavement. The one who was hit comes first.
- The camera stands still for most of a fight. When it moves, every sprite has to.
- While the train passes there is one car, no more.
- Each layer has a fixed share of the sprites, see `NGGraphicSetBands` in `main.c`. The houses
  and the sky are in one where nothing else comes and goes, so they never have to move to other
  sprites. All of them together are more than one VBlank uploads.
- `NGCameraPlanScale` gives the layers the sprites for the widest view from the beginning, for
  the same reason.

## Source

```
rottenapple/
├── src/
│   ├── main.c       # The course of the game, from the title to the ending; camera
│   ├── stage.c      # Who waits where on the street, trash cans and what is in them
│   ├── world.c      # Ninth Avenue: light, trains, cars, birds, steam, neon
│   ├── fighter.c    # What everybody has in common: falling, lying, being lit
│   ├── hero.c       # Lou: hits, parry, roll, jumps
│   ├── grapple.c    # What he does to people that he has got hold of
│   ├── foes.c       # The gang and the Landlord, and how they take turns
│   ├── effects.c    # Sparks, dust, shock waves
│   ├── game_hud.c   # Life bars, score, dialogs, large text
│   └── cast_data.c  # Numbers about the pictures, written by art/cast.py
├── art/             # Scripts that draw all pictures and synthesize all sounds
├── assets/          # What they wrote, and the songs
└── assets.yaml      # Asset definitions
```

A new attack is one line in a table: frames, how long each one shows, which of them hit,
and where. A new grip needs a pose of Lou and one of his victim, and a line in `grapple.c`
that says which belong together. All opponents have the same list of poses, so every grip
works on all of them.

## The art

Nothing in this demo was drawn by hand or recorded, scripts made it all. The people are 3D
models: `art/figure.py` is a skeleton that all of them share, `art/people.py` their bodies
and clothes, and `art/moves_lou.py` and `art/moves_foes.py` the poses. `art/render.py` ray
marches them. A pixel takes the material that most of its samples hit and one step of that
material's color ramp, and an outline goes around the figure. So sprites have hard edges and
few colors, without dithering or smoothing. `art/city.py` draws the street, and
`art/sound.py` makes the sounds from sine waves and noise. To change something:

```bash
pip install numpy numba pillow pyyaml
python3 art/make_art.py          # Everything, in about three minutes
python3 art/make_art.py city     # One module
```
