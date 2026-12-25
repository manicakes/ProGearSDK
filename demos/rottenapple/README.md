# Rotten Apple

A beat 'em up in the New York of the eighties. Lou is the super of number 418, Ninth
Avenue. The new landlord wants everybody out by tonight and has sent his boys to ask, so
Lou takes out the garbage.

![The title, a piledriver, Tank swung around by his feet, and the Landlord with his cane](screenshots.png)

One street with three fights, a boss more than half again as tall as everybody else, and an
ending. It takes about four minutes. A tutorial before it shows all moves on a control panel,
one after the other. A goes to the next one, and START skips the rest.

The second level is in the making: a subway platform, and a ride on the train. So far Lou can
only walk through it, see "The subway".

## Building

```bash
make          # Build ROM files (automatically builds the SDK library first)
make mame     # Build and run in MAME
make mame PERF=1   # The same with hardly a late frame, see "The budget"
make mame START=platform   # Begin in the subway station, or with START=ride in the train
make check    # Check formatting, and lint
```

`make mame` needs your NeoGeo BIOS file, `neogeo.zip`. Put it in `bios/` at the top of the
SDK, or name its directory with `NEOGEO_BIOS_PATH`.

## Controls

| Input | Does |
|---|---|
| Joystick | Walk, also up and down the pavement |
| A | Hit: jab, jab, cross, and an uppercut. With forward, the last one is a kick. Lou steps after whom he has hit, so that the next blow lands too |
| B | Jump. A in the air is a jump kick |
| C, standing still | Parry |
| C, with a direction | Roll. Hardly anything hurts Lou meanwhile |
| D, close to somebody | Grab, see "Grips" |
| A and B | Lariat: hits everybody around, and costs some life |
| Start | Pause |

**Parry.** Press C just before a blow lands. The attacker loses balance, and A is now a
critical hit. A parry that comes too early leaves Lou open. Every blow also fills the blue
bar under a life bar: when it is full, the guard breaks and the critical hit is free. A red
flash over somebody's head means that this attack cannot be parried, only avoided.

**Grips.** To throw somebody, stand close to them and press D. Once Lou has them:

| Input | Does |
|---|---|
| A | Headbutt, up to three |
| C | Knee |
| Back and A | Suplex |
| Forward and A | Lifts them over his head and throws them |
| B | Spinning piledriver. Joystick steers it, and the landing knocks over who is near |
| D | Swings them around by the feet, into the others, and lets go |

**People on the ground.** Walk up to them. A stomps, also on those who are beaten. D pulls them up again by the feet, and
an A on the way down from a jump is an elbow drop.

All of this works on the Landlord too. He only has to be dazed or on the ground first.

Trash cans break, and may have dinner in them, or only what somebody drank. Who is thrown hits
everybody on the way.

## What to look at

| On screen | How |
|---|---|
| Fighters of 105 to 125 pixels, and a boss of nearly 190 with a cane. Lou has 215 frames, the others about 110 each | Actors with trimmed frames. A table says how long each one shows, and which one hits |
| A night street that lights everybody: street lamps in the amber of the 80s, a burning barrel, headlights, the windows of the train, and the colors of the shops one walks past | `dynlight.h` works out a palette for each person from the directions of their surfaces |
| Cars, trash cans, the mailbox and the booth catch the same light | `NGLitCreate` and `NGLitFollow` for each of them, and `lit.h` gives light to as many as a frame has time for |
| The pavement is lit too | `NGLitCreateFloor`: a palette for every 16 pixels, and two rows of them |
| Jumps, throws, and cans that hop | `NGActorSetElevation` lifts the picture, and a shadow from `NGActorAttachShadow` stays on the street |
| Whoever stands closer to the viewer is in front | `NGSceneSetGround` and `NGActorSetDepthFromY`. `NGActorSetDepthBias` puts somebody who is held in front of the one who holds them, or behind |
| A punch hits only people at the same depth and height | `NGActorVolumeOverlap` with the reach from the table of attacks |
| The camera steps back when a fight spreads out, for a piledriver, and for the boss | Hardware shrinking, `NGCameraSetTargetScale`. The camera takes a step in the frames that have time for one |
| Clouds, skyline, houses and the road, elevated line, train | `NGParallax`. The far ones do not follow the zoom |
| 64 colors in the shops, 48 in the dark houses above them, 50 in the skyline, as many in the train | `mode: highcolor`: the houses have 60 palettes, and each 16x16 tile uses the one that suits it best. It could be 700 colors, but a street with few of them looks more like somebody has drawn it |
| The train shakes the street: cans hop, pigeons fly up, windows light the fighters | `NGCameraShake` on the beat of the wheels |
| Taxis, vans, people on the other side, steam, neon, a newspaper, a rat | Actors that go around for ever. There are never more than 84 |
| Impacts | Some frames of standstill, a flash of light, and slow motion for the big ones |
| The tutorial | Nothing in it is recorded. A lesson is a list of what to do with the stick and the buttons, and Lou gets it the way he gets a player's hands. The control panel shows the same list |
| Life bars, dialogs, score | Fix layer: `NGGauge`, `NGCounter`, `NGTextBox`, a font of its own |
| Music | Four sequenced FM songs |

## The subway

`START=platform` and `START=ride` begin in one of the two places. There is nobody to fight yet.
Lou can walk around in them, and START goes from one to the other. The local also gets him there:
walk up at one of its open doors. From there he finds the way alone, around whoever stands next to
it. A bench and the building site block two of the doors.

An express does not stop here. First comes its wind, and papers fly up from the tracks. Then it
roars through in one long light. The local comes after it. When it is slow enough, its windows throw
their light on everybody one by one.

In the train, an express comes toward it on the next track, and later the lights fail. Then there is
only what comes in from outside, the lamps of the tunnel, and two tubes that glow on a battery. The
train goes to the right all the time, so whatever is outside goes to the left: the tunnel with the
13 pixels per frame that are 30 miles per hour for somebody of Lou's size, and the express with 26.

| On screen | How |
|---|---|
| The tiled wall, the platform, and the inside of the car change with the light, place by place | `mode: lit` in `assets.yaml` gives every 16 or 32 pixels palettes of their own, and `NGLitCreatePicture` keeps them up to date |
| A tube that is about to fail, a red lantern, the yellow beacon of the building site | `NGDynLightSetLamps` and a few numbers per frame |
| Somebody welds behind the barricade. Sparks at the third rail light the tunnel blue | Lights that jump between dark and very bright. The wall across the tracks has lights of its own, because it moves more slowly |
| Windows of trains, and lamps of the tunnel, sweep over people, seats and walls | Beams, `NGDynLightSetBeams`: a row of lights that costs hardly more than one. The engine works out only the places that an edge of a beam has reached. What rushes past has one long beam: single windows would only flicker |
| The tubes come back one by one, and stutter | `NGDynLightSetLamps` again: the car has seven of them, and those near the camera share four lights |
| A rat runs in the dark, and stops while light falls on it | `NGDynLightBeamAt` says whether a beam is on it |
| Up to 96 sprites on a line, which is all there are, and a train as wide as the picture | `NGParallaxSetWindow`: where the train is, the wall behind it takes no sprites |
| Straps and people sway with the train, and the picture hops at the joints of the rails | One number for the whole car, and `NGCameraSetSway` |
| Cans and a bottle roll around, bump into each other, and fly away when somebody kicks them | `physics.h`, with the floor as a world of its own. The train is its gravity. A few lie on the street too, and there `NGEngineLinesLeft` lets them wait when a fight needs the time |
| The place is complete when the picture appears | `NGLitLightAll` lights everything that the camera shows at the end of the init function |

## The budget

In a fight about one frame in twenty comes late. With `PERF=1` it is one in 300, or one in five
seconds: the engine works one frame ahead (`NGEngineLimits.frames_ahead`), so a frame may take
long when its neighbours do not. Nothing looks different, but what you do appears one frame
(17 ms) later.

A line of the picture can show 96 sprites, and when four people stand next to each other in
front of a van, that is where it ends: in about one frame of sixteen a piece of a lamp post or
of the text goes missing.

These are the things that keep it that fast:

- Light takes only the time that a frame has left, and only what a light has changed for gets
  new colors: one or two people at a time, and a few zones of the pavement. `lit.h` decides
  that. Fighters have a high priority, furniture and trash cans a low one.
- The camera stands still for most of a fight. When it moves, every sprite has to.
- The camera steps back to one of two places, see `ZOOM_FIGHT` in `world.h`. The hardware counts
  sprites in steps of 16 lines, also when they are shrunk. At these two sizes the houses are a
  whole number of steps high. Anywhere else their last row, where hardly anything is left to
  see, takes 30 sprites from the lines where people stand.
- Nothing has specular light. The highlights are in the drawings, and without it a palette takes
  half of the time.
- While the train passes there is one car, no more.
- Each layer has a fixed share of the sprites, see `NGGraphicSetBands` in `main.c`. The houses
  and the sky are in one where nothing else comes and goes, so they never have to move to other
  sprites. All of them together are more than one VBlank uploads.
- The road is the lowest row of the houses and moves with them. With a speed of its own it would
  need 27 more sprites, and only 19 are left at the worst moment.
- `NGCameraPlanScale` gives the layers the sprites for the widest view from the beginning, for
  the same reason.

## Source

```
rottenapple/
├── src/
│   ├── main.c       # The course of the game, from the title to the ending; camera
│   ├── tutorial.c   # All moves on a control panel, before the game begins
│   ├── stage.c      # Who waits where on the street, trash cans and what is in them
│   ├── world.c      # What all places need: camera, flashes, quakes, a light for people
│   ├── place.h      # What a place has to bring along
│   ├── street.c     # Ninth Avenue: light, trains, cars, birds, steam, neon
│   ├── platform.c   # The subway station: express, local, building site, commuters
│   ├── ride.c       # The train: what passes outside, and the blackout
│   ├── loose.c      # Cans and bottles that roll around in it, and a few on the street
│   ├── decor.c      # People and things that are only there
│   ├── fighter.c    # What everybody has in common: falling, lying, being lit
│   ├── hero.c       # Lou: hits, parry, roll, jumps
│   ├── grapple.c    # What he does to people that he has got hold of
│   ├── foes.c       # The gang and the Landlord, and how they take turns
│   ├── effects.c    # Sparks, dust, shock waves
│   ├── game_hud.c   # Life bars, score, dialogs, large text
│   ├── cast_data.c  # Numbers about the pictures of people, written by art/cast.py
│   ├── things_data.c # The same for things, written by art/things.py
│   └── subway_data.c # And for the subway, written by art/subway.py
├── art/             # The drawings, and the scripts that make assets of them
├── assets/          # What they wrote, and the songs
└── assets.yaml      # Asset definitions
```

A new attack is one line in `art/pictures.py`, which drawings and how long each one shows, and
one in a table of the game: which of them hits, and where. A new grip needs pictures of Lou and
of his victim, a line in `art/grips.py` with the places of his hands, and one in `grapple.c`
that says which belong together. All opponents have the same list of moves, so every grip works
on all of them.

## The art

The pictures are the work of [Retro Diffusion](https://retrodiffusion.ai), a model for pixel
art. An older version of this demo had 3D models for people, and snapshots of their poses were
what it began with. So angles and the places of hands were right from the start.

A model leaves traces: speckles, detail everywhere, faces that change from picture to picture.
[`art/STYLE.md`](art/STYLE.md) has the rules against that, and `art/check.py` measures those that
can be measured. `make check` runs it. The most important one is that all poses of a person are on
as few canvases as possible, 564 poses on 47 of them, with the first one as reference for the
others. So everybody keeps the same face and the same clothes in all moves. Breathing, swaying and
struggling are loops of eight pictures that were made from one clean drawing, so their details stay.

`art/drawn/` has the 112 drawings, `places.json` in there where the poses are, and `prompts.json`
what was asked for each of them. `art/retro.py` asks again, or for something new. What comes back
is no sprite yet. These scripts make one of it:

| Script | Does |
|---|---|
| `drawings.py` | Cuts the figures out, gives all pictures of a person the same 15 colors, and takes speckles away |
| `pictures.py` | Which drawings a move is made of, how long each one shows, and how it is turned |
| `cast.py` | Sheets and tables of the five characters |
| `grips.py` | Where Lou's hands are in every picture of a grip |
| `light.py` | Guesses from place and brightness where each of the 15 colors faces, for `dynlight.h` |
| `street.py` | Joins three drawings to one street, and makes the houses above the railway dark, except for their windows |
| `rolling.py` | Cans and a bottle in 16 positions, turned as on a lathe |
| `subway.py` | The station, the car, the trains, and everybody in them. Dark places are gray in the drawing, so that the light alone gives them a color |
| `panel.py` | Puts the control panel of the tutorial together, with all buttons up and all of them down |
| `letters.py` | The shapes of the large letters, pixel by pixel. Their colors are from a drawing |
| `things.py`, `effects.py`, `lettering.py` | Everything else |

Drawn by scripts are only the shadows, the steam, the letters, the neon sign of the hotel, and the
green plate on the lamp post. The mouths of people who get hit are drawn by hand: the model likes to
let them smile. So are the windows of the first houses, whose glass had the color of the wall. The
Landlord had a stop sign at first, and `prompts.json` still asks for it on five of his canvases. A
script has put the cane in its place. The model draws beautiful letters, but no two of them on the
same pixel grid.
`art/sound.py` makes the sounds from sine waves and noise. To change something:

```bash
pip install numpy pillow pyyaml
python3 art/make_art.py          # Everything, in less than a minute
python3 art/make_art.py street   # One module
```
