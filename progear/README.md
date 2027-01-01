# ProGearSDK Game Engine

High-level game engine for NeoGeo development.

The SDK provides abstractions for building games using **Scenes**, **Actors**, and **Cameras**. It handles sprite management, animation, physics, and rendering so you can focus on gameplay.

The SDK builds on top of the HAL. Runtime components (startup code, linker script, Z80 driver, ROM data) are provided by the HAL - see [HAL documentation](../hal/).

## Building

```bash
make              # Build libprogearsdk.a (requires HAL)
make clean        # Remove build artifacts
make format       # Auto-format source files
make lint         # Run static analysis
```

Output: `build/libprogearsdk.a`. The API documentation is made at the top of the repository,
with `make docs`.

## Usage

Include the master header to access all SDK (and HAL) functionality:

```c
#include <progear.h>
```

## Core Concepts

### Scene

The **Scene** is the stage where your game takes place—an infinite canvas with a coordinate system:

- **X axis**: 0 at left, increases going right (no limit)
- **Y axis**: 0 at top, increases going down (max 512 pixels)
- **Z axis**: Render order (higher Z = drawn in front)

The scene manages all objects and renders them in correct order.

### Actor

An **Actor** is any visual object: player, enemies, projectiles, platforms. Actors are created from visual assets and placed into the scene.

Each actor has:
- **Position** (x, y): Scene coordinates (fixed-point)
- **Z-index**: Depth in render order
- **Animation**: Current frames and playback
- **Appearance**: Palette, visibility, flipping

### Camera

The **Camera** is your viewport into the scene—a 320x224 window that determines what's visible on screen. The camera can track actors, shake, and zoom.

### Limits

There is room for 64 actors, or up to 128 with `NGEngineInitWith()`. A frame can have
381 sprites, and 96 sprites on a line. A sprite is 16 pixels wide, so a 64 pixel wide
actor takes 4 of each. Whatever is outside the camera takes none.

### How They Work Together

```
┌─────────────────────────────────────────────────────────────┐
│                         SCENE                               │
│   (infinite canvas with X, Y, Z coordinates)                │
│                                                             │
│     ┌─────────────────────┐                                 │
│     │       CAMERA        │  ← Viewport (320x224)           │
│     │   ┌───┐             │                                 │
│     │   │ A │  Actor      │                                 │
│     │   └───┘             │                                 │
│     │         ┌───┐       │                                 │
│     │         │ A │       │                                 │
│     │         └───┘       │                                 │
│     └─────────────────────┘                                 │
│                                                             │
│               ┌───┐                                         │
│               │ A │  ← Actor outside camera (not visible)   │
│               └───┘                                         │
└─────────────────────────────────────────────────────────────┘
```

## Getting Started

### Define Assets (assets.yaml)

```yaml
visual_assets:
  - name: player
    source: assets/player.png
```

### Write Your Game (src/main.c)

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
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_UP))    NGActorMove(player, 0, FIX(-2));
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_DOWN))  NGActorMove(player, 0, FIX(2));

        NGEngineFrameEnd();
    }
}
```

## Modules

Every function is documented in the headers in `include/`.

### engine.h - Game Loop

```c
NGEngineInit()              // Initialize all subsystems
NGEngineInitWith(limits)    // The same, for more or fewer actors than by default
NGEngineFrameStart()        // Wait for VBlank, upload what changed, read the controllers
NGEngineFrameEnd()          // Animate, move the camera, work out what changed on screen
NGEngineSetFrameInterval(2) // 30 frames per second
NGEnginePause()             // Freeze animations and physics, e.g. for a menu
```

Setters such as `NGActorSetPos()` only take notes. Nothing appears until the next
`NGEngineFrameStart()`, so a frame is never seen half finished, and objects that do
not change cost next to nothing.

**Working one frame ahead.** A game that needs half of the time in most frames still jerks
when one takes too long, because somebody appears or the camera zooms. One setting avoids that:

```c
static const NGEngineLimits limits = {.actors = 96, .graphics = 112, .frames_ahead = 1};
NGEngineInitWith(&limits);              // What is left out keeps its default
```

A finished frame then waits for its VBlank, whose interrupt uploads it, and the game already
works on the next one. A frame has almost twice as long, and only the average has to fit. It
takes 6.6 KB of RAM, and what a controller does is seen one frame (17 ms) later. The code of
the game stays the same. In a beat 'em up with four large people on a busy street it was the
difference between one late frame in twenty and one in 300.

RAM is short: 64 KB, and a quarter of that goes to these tables. A game that uses nothing from
`lighting.h` sets `.no_lighting = 1` and has 3 KB more in `ng_arena_state`.

Work that nobody misses for a moment can wait until there is time for it:

```c
if (NGEngineLinesLeft() >= 300 || ++waited == 3) {      // Lines of 768 cycles, 264 for each picture
    waited = 0;
    NGPhysWorldUpdate(floor, on_collision, user_data);
}
```

The tables for actors and graphics take RAM as well. If there is not enough left for this, or for
what a game allocates later, a debug build says so in its log. Ask for as many as the game needs.

### actor.h - Game Objects

```c
// Lifecycle
NGActorHandle actor = NGActorCreate(&NGVisualAsset_player);
NGActorAddToScene(actor, x, y, z);
NGActorRemoveFromScene(actor);
NGActorDestroy(actor);

// Position. The anchor is the point of the picture that sits on it
NGActorSetAnchor(actor, NG_ANCHOR_BOTTOM);
NGActorSetPos(actor, x, y);
NGActorMove(actor, dx, dy);
NGActorSetDepthFromY(actor, 1);         // Whoever stands lower is in front

// Animation
NGActorSetAnimByName(actor, "walk");
NGActorSetFrame(actor, frame);
NGActorAnimDone(actor);

// Appearance
NGActorSetVisible(actor, 1);
NGActorSetPalette(actor, palette);
NGActorSetHFlip(actor, 1);
NGActorSetScale(actor, 128, 128);       // 256 is full size
NGActorSetScreenSpace(actor, 1);        // Ignore the camera
NGActorSetFlicker(actor, 1);            // Take turns when a line has too many sprites

// Carry something: it follows, flips and scales with its parent
NGActorAttach(sword, actor, 20, -30, 1);
NGActorAttachBody(actor, body, 0, 0);   // Follow a physics body

NGActorPlaySfx(actor, sfx_index);       // Panned by the place on screen
```

In a game with a street to walk up and down on, y says where somebody stands, and a
height says how far above that place they are. `NGSceneSetGround()` is in `scene.h`:

```c
NGSceneSetGround(228, 10, 3);           // z is 10 at y 228, and 3 more for each pixel closer
NGActorSetDepthFromY(actor, 1);         // z comes from the place on that ground
NGActorSetDepthBias(actor, 1);          // In front of others who stand at the same place
NGActorAttachShadow(shadow, actor, 0, 1, 2);  // Follows, but stays on the ground

NGActorSetElevation(actor, FIX(40));    // Up on the picture, but as far away as before
if (NGActorFall(actor, &speed, FIX(0.4)))     // One frame of a jump or fall
    land(actor);
```

### camera.h - Viewport

```c
NGCameraSetPos(x, y);
NGCameraSetScale(192);                  // 0.75x: any value from 128 to 256
NGCameraSetTargetScale(128);            // Zoom smoothly, until 640x448 are visible
NGCameraSetZoomSpeed(FIX(0.25));        // 4 of the 256 steps per frame
NGCameraPlanScale(128);                 // Have the sprites for that ready from the beginning

NGCameraTrackActor(actor);
NGCameraTrackActors(fighter_a, fighter_b, 48, 32);  // Zoom to keep both in view
NGCameraSetDeadzone(width, height);
NGCameraSetFollowSpeed(speed);
NGCameraSetLookAhead(40, 0, FIX(0.1));
NGCameraSetBounds(world_width, world_height);       // 0 is unlimited

NGCameraShake(intensity, duration);
NGCameraSetSway(x, y);                              // Aside by some pixels, for a train or a ship
NGCameraWorldToScreen(wx, wy, &sx, &sy);
```

A zoom draws everything in the scene at another size, which is the most expensive thing that a
camera can do. So it looks at the clock: when the time is short, it takes fewer and larger
steps, and the whole zoom takes no longer for that. If many wide layers zoom,
`NGCameraPlanScale()` keeps their additional sprites from being uploaded all at once.

### parallax.h - Background Layers

```c
NGParallaxHandle hills = NGParallaxCreate(
    &NGVisualAsset_hills,
    NG_PARALLAX_WIDTH_INFINITE,         // Repeat sideways forever
    0,                                  // Height of the picture
    FIX(0.5), FIX(0.5));                // Half the speed of the camera
NGParallaxAddToScene(hills, offset_x, offset_y, z);
NGParallaxSetAutoScroll(hills, FIX(0.25), 0);       // Clouds
NGParallaxSetWindow(hills, 100, 320);               // Only what a train in front does not hide
```

### tilemap.h - Levels

Levels come from [Tiled](https://www.mapeditor.org), see [tools](../tools/).

```c
NGTilemapHandle level = NGTilemapCreate(&NGTilemapAsset_level1);
NGTilemapAddToScene(level, 0, 0, 0);

// Move a box and stop it at walls. Corrects position and speed
u8 hit = NGTilemapResolveAABB(level, &x, &y, half_w, half_h, &vx, &vy);
if (hit & NG_COLL_BOTTOM) { /* landed */ }      // The bits are in collision.h

// Change the level while the game runs: doors, bricks
NGTilemapEnableMutable(level, &ng_arena_state);
NGTilemapSetTile(level, tile_x, tile_y, tile_entry);
NGTilemapSetCollision(level, tile_x, tile_y, 0);
```

### physics.h - Rigid Bodies

```c
NGPhysWorldHandle world = NGPhysWorldCreate();
NGPhysWorldSetGravity(world, 0, FIX(0.2));
NGPhysWorldSetBounds(world, left, right, top, bottom);
NGPhysWorldSetTilemap(world, level);    // Bounce off walls and floors

NGBodyHandle body = NGPhysBodyCreateCircle(world, x, y, FIX(16));
NGPhysBodySetVel(body, vx, vy);
NGPhysBodySetRestitution(body, FIX(0.8));

NGPhysWorldUpdate(world, on_collision, user_data);  // Once per frame
```

The plane can also be a floor seen from above, where gravity is what makes things roll. A can on
the floor of a train, and the feet of the hero, who kicks it away when he walks into it:

```c
NGPhysWorldHandle floor = NGPhysWorldCreateIn(&ng_arena_state, 5);  // 5 bodies, 0.4 KB
NGPhysBodySetDamping(can, FIX(0.01));       // It slows down by itself
NGPhysBodySetStatic(feet, 1);
NGActorAttachBody(can_actor, can, 0, 0);

NGPhysWorldSetGravity(floor, push_x, push_y);       // What the train does in this frame
NGPhysBodyMoveTo(feet, NGActorGetX(hero), NGActorGetY(hero));
NGPhysWorldUpdate(floor, on_collision, user_data);
```

A world from `NGPhysWorldCreate()` has room for 32 bodies and takes 2 KB of RAM. A world in which nothing
moves or touches costs next to nothing, so things may lie around until somebody kicks them.

### hitbox.h - Combat

Boxes are drawn per frame in `assets.yaml`, and follow flips and scale.

```c
NGCombatBeginAttack(attacker);          // At the start of a move
NGHit hit;
if (NGCombatStrike(attacker, defender, &hit) == NG_STRIKE_HIT) {
    spawn_spark(hit.contact_x, hit.contact_y);  // Once per attack and defender
}
```

On a street, `NGCombatStrikeEx()` also asks whether both stand about equally far away. The
boxes are compared as if both stood in the same place, so heights count and the way up the
picture does not.

An attack can also be a few numbers instead of drawn boxes. They are measured from where
somebody stands, and turn around with them:

```c
static const NGVolume KICK = {.back = 10, .front = 62, .low = 30, .high = 70, .depth = 12};
static const NGVolume BODY = {.back = -15, .front = 15, .low = 0, .high = 98};
NGRect where;
if (NGActorVolumeOverlap(attacker, &KICK, defender, &BODY, &where))
    spawn_spark(where.x, where.y);
```

### pool.h - Bullets, Enemies, Coins

```c
typedef struct {
    NGActorHandle actor;                // Must be first. The pool fills this in
    fixed x, y;
} Bullet;

NGPool bullets;
NGPoolConfig cfg = {.arena = &ng_arena_state,
                    .stride = sizeof(Bullet),
                    .capacity = 24,
                    .asset = &NGVisualAsset_bullet};
NGPoolInit(&bullets, &cfg);
Bullet *b = NGPoolSpawn(&bullets);      // NULL when all are in use
for (Bullet *i = NGPoolFirst(&bullets); i; i = NGPoolNext(&bullets, i)) {
    if (off_screen(i))
        NGPoolRetire(&bullets, i);
}
```

### screen.h - Title, Game, Game Over

```c
NGScreenRegister(SCREEN_TITLE, "Title", title_init, title_update, title_cleanup);
NGScreenRegister(SCREEN_GAME, "Game", game_init, game_update, game_cleanup);
NGScreenStart(SCREEN_TITLE);
for (;;) {
    NGEngineFrameStart();
    NGScreenUpdate();                   // An update function returns the next screen
    NGEngineFrameEnd();
}
```

### level.h - Levels With Colors of Their Own

All sprites share 240 palettes, and one rich background can take half of them. List what belongs
to a level in `assets.yaml`, and each level can have them for itself:

```yaml
levels:
  street: [houses, train, taxi]
  docks: [harbor, crane, taxi]          # Something can be in several levels
```

```c
static void docks_init(void) {
    NGLevelLoad(NGLEVEL_DOCKS);         // First, then create what is in it
    harbor = NGParallaxCreate(&NGVisualAsset_harbor, 320, 224, FIX(0.5), FIX(1));
}
```

What is in no list, like the player, is there in the whole game.
[The asset tool](../tools/README.md#levels) has the details.

### lighting.h - Colors of the Whole Scene

```c
NGLightingFlash(20, 20, 20, 8);         // Lightning

NGLightingLayerHandle dusk = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
NGLightingSetTint(dusk, 8, -4, -8);
NGLightingFadeBrightness(dusk, FIX(0.7), 60);
NGLightingExcludePalette(palette);      // Stays bright

// Worked out in advance by the asset tool, so that it costs no time in the game
NGLightingLayerHandle night = NGLightingPushPreset(NG_LIGHTING_PREBAKED_NIGHT, 60);
NGLightingPopPreset(night, 60);
```

### lit.h - Lights at a Place

```c
static NGDynLightWorld street;
NGDynLightWorldInit(&street, 6, 6, 10);                             // Dark, and a little blue
NGDynLightSetPoint(&street, 0, 400, 80, 60, 31, 24, 12, 240);       // A lamp

NGLitHandle light = NGLitCreate(&street, &hero_material, palette);  // Shaded from its side
NGLitFollow(light, hero, 0, -50);                                   // Lit at the middle of the body
NGLitSetPriority(light, NG_LIT_HIGH);                               // Twice as often as the others

u8 colors = NGPalAlloc(44);                                         // 22 columns fill the screen
NGTilemapSetZonePalettes(pavement, colors, 22, 1);                  // One palette for each of them,
NGTilemapSetZoneSplit(pavement, 2);                                 // others from the third row on
NGLitCreateFloor(&street, pavement, pavement_colors, 236, 266);     // Lit at these two y

NGLitCreatePicture(&street, wall);                                  // A layer with `mode: lit`

NGLitFlash(light, white, 3);                                        // A blow lands
NGLitLightAll();                                                    // At the end of an init function
```

Move the lights and the actors, the rest happens by itself. A palette with 15 colors takes
12 of a frame's 264 lines in the light of one lamp and 40 in that of four, so `lit.h` gives
each frame as many as it has time for: those whose turn it is, which are in the picture, and
which a light has changed for. `NGLitSetBudget()` sets how much time that may be at least and
at most. Floors are flat, so a place on them takes less than a third of that, and where
lights add up to too much there, they get weaker but keep their color. There can be eight lights.
One that is out of reach costs next to nothing, so all lamps of a street can shine all the time.

When all lamps of a room go out, that spreads over some frames and looks like a fade. To have it
in a single picture, prepare it:

```c
static NGDynLightWorld dark;
NGDynLightWorldInit(&dark, 4, 4, 8);
NGLitPrepare(&street, &dark);                                       // About a second before

if (is_time && NGLitSwitch())                                       // Ask in every frame:
    is_time = 0;                                                    // street is like dark now
```

The colors wait in the palette bank that nobody sees, so this does not go together with
`NGPalSetBank()` or `raster.h`.

A [picture with `mode: lit`](../tools/#backgrounds-that-lights-shine-on) is lit place by place like
a floor, but with all of its colors.

Two more things make light. Beams are patches of light that move over everything, like that of
lamps outside the windows of a train:

```c
static const NGDynLightBeams lamps = {.every = 512,  // One patch every 512 pixels,
                                      .width = 110,  // so wide,
                                      .edge = 15,    // with an edge that is not sharp
                                      .lean = 4,     // and lower parts farther to the right
                                      .bottom = 320, .r = 27, .g = 16, .b = 4,
                                      .from_x = 60, .from_y = -30, .from_z = 40};
NGDynLightSetBeams(&train, &lamps);
NGDynLightMoveBeams(&train, tunnel_x);               // Every frame
```

Patches that pass a place more than about twice in a second look like a flicker, most of all on a
floor. For something that fast use one patch as long as the whole thing, with `.every = 0`.

And a level can have more lamps than the eight lights of a world. The closest ones shine:

```c
static const NGDynLamp tubes[5] = {{120, 90, 40, 28, 30, 26, 200}, {360, ...}, ...};
NGDynLightSetLamps(&train, 0, 3, tubes, brightness, 5, middle_of_the_picture);
```

`dynlight.h` below it has the lights and materials, and works out one palette at a
time. A material says for each color of a palette in which direction it faces. The asset
tool makes it from a normal map, see [tools](../tools/#normal-maps). Highlights
(`specular`) double the time.

### raster.h - Effects From Line to Line

```c
NGRasterInit(&ng_arena_persistent, 300);

NGRasterAddGradient(0, 120, NG_RGB(4, 2, 12), NG_RGB(31, 18, 8));   // Sky
NGRasterAddWave(graphic, 120, 104, 2, 3, 40, 4);                    // Water
NGRasterHandle floor = NGRasterAddLean(floor_graphic, 160, 64, 2);  // Floor in perspective
NGRasterSetLean(floor, FIX(0), camera_x);                           // Every frame
```

Several effects run at the same time. Each step costs about 330 cycles in the timer
interrupt: a gradient over the whole screen with a step every 4 lines takes a tenth of
the frame.

### hud.h and sprite_text.h - Life Bars, Scores, Credits, Dialog

```c
NGGauge life;                           // A life bar on the fix layer, exact to the pixel
NGGaugeInit(&life, 2, 4, 14, 100, 0);
NGGaugeSetTrail(&life, 20, 1);          // What was lost shrinks a bit later
NGGaugeSet(&life, health);
NGGaugeUpdate(&life);

NGCounter score;                        // Rolls up to its value
NGCounterInit(&score, 28, 2, 7, 0);
NGCounterSet(&score, points);
NGCounterUpdate(&score);

NGCredits credits;                      // "CREDIT 02" or "FREE PLAY", nothing at home
NGCreditsInit(&credits, NG_ARCADE_P1, NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_BOTTOM), 0);
NGCreditsUpdate(&credits);

NGTextBox box;                          // Dialog, letter by letter, page by page
NGTextBoxInit(&box, 3, 20, 34, 6, 0);
NGTextBoxOpen(&box, "Who goes there?\fSpeak!");
NGTextBoxUpdate(&box);

// Large letters made of sprites, which can grow and shrink
NGSpriteText *combo =
    NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_big_font, 8, NG_GRAPHIC_LAYER_UI);
NGSpriteTextSet(combo, "12 HITS");
NGSpriteTextPlace(combo, 160, 60, 256);
```

### flapboard.h - A Board of Split Flaps

The board of an old station. Each place has a drum of flaps that only turns forward, letter by letter,
until the right one is there. The asset has a few pictures for each character of the drum, in its order:
the letter at rest, and then the flap that falls over it.

```c
static const NGFlapBoardConfig config = {
    .flaps = &NGVisualAsset_flaps, .drum = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", .steps = 3,
    .columns = 27, .rows = 7, .pitch = 10, .layer = NG_GRAPHIC_LAYER_BACKGROUND,
};
NGFlapBoard *board = NGFlapBoardCreate(&ng_arena_state, &config);
NGFlapBoardSetPos(board, 24, 60);
NGFlapBoardSet(board, 0, 0, "11:50 WHITE PLAINS");      // It is there already
NGFlapBoardPrint(board, 0, 1, "NOW BOARDING", 2);       // Turns, each letter 2 frames after the last

u16 fallen = NGFlapBoardUpdate(board);                  // Each frame. So many clicks are to be heard
if (NGInputPressed(NG_PLAYER_1, NG_BTN_A))
    NGFlapBoardHurry(board, 1);                         // Only the last two flaps of each letter
if (!NGFlapBoardIsTurning(board, 1))
    ;                                                   // All of the line can be read
```

It is a single graphic with one sprite for each column. While 80 flaps fall it takes about a fifth of a
frame. A flap takes 6 bytes of RAM and 4 for each of its tiles.

### transition.h - From One Place to the Next

```c
// The room burns away, and the next one opens with a circle around the hero
static const NGTransition out = {.wipe = &NGWipe_patches, .tiles = &NGWipeTiles_burn, .frames = 60,
                                 .edge = NG_RGB(31, 13, 2)};
static const NGTransition in = {.wipe = &NGWipe_circle_out, .frames = 40};

NGTransitionCover(&out);                // It goes on by itself

if (NGTransitionIsCovered()) {          // Every frame. Nobody sees what happens now
    load_next_room();
    draw_life_bars();                   // They appear together with the picture
    NGCameraWorldToScreen(hero_x, hero_y, &x, &y);
    NGTransitionSetFocus(x, y);
    NGTransitionReveal(&in);
}
```

Any combination works, in any color:

- **Wipe**, what goes first: `right`, `left`, `down`, `up`, `diagonal`, `blinds`, `clock`, `patches`,
  `scattered`, `everywhere`, and around a focus `circle_in`, `circle_out`, `box_in`, `box_out`,
  `curtain_in`, `curtain_out`. An own one is a small table, see `NGWipe`.
- **Tiles**, how each part goes: `dots` like a fade, `diamonds`, or `burn` with a glowing edge. Own
  ones come from `fix_tiles`, see `NGWipeTiles`.
- **`tile_frames`**, how soft the edge is: few for a hard one, as many as `frames` for an even fade.

It is made of tiles of the fix layer, so it needs no sprites. The colors 8 to 11 of one fix palette
are all it takes, and a frame of it costs 25 to 65 lines.

### ui.h - Menus

```c
NGMenuHandle menu = NGMenuCreateDefault(&ng_arena_state, 10);
NGMenuSetTitle(menu, "OPTIONS");
NGMenuAddItem(menu, "Resume");
NGMenuAddSeparator(menu, "---");
NGMenuAddItem(menu, "Quit");
NGMenuShow(menu);

// Every frame
NGMenuUpdate(menu);
if (NGMenuConfirmed(menu)) {
    u8 selected = NGMenuGetSelection(menu);
}
```

`NGMenuCreateFix()` makes a menu without sprites.

### spring.h - Numbers That Swing Into Place

```c
NGSpring size;                          // For titles, menus, counters that jump when they change
NGSpringInit(&size, FIX(0), NG_SPRING_BOUNCY_STIFFNESS, NG_SPRING_BOUNCY_DAMPING);
NGSpringSetTarget(&size, FIX(256));
NGSpringImpulse(&size, FIX(20));        // A push

NGSpringUpdate(&size);                  // Every frame
NGSpriteTextPlace(title, 160, 60, (u16)NGSpringGetInt(&size));
```

### graphic.h, rig.h, scaler3d.h, flipbook.h - Below and Beyond Actors

- `graphic.h`: a rectangle of hardware sprites, which everything above is made of.
  `NGGraphicSetBands()` divides the 381 sprites between the layers. A graphic whose
  layer has no sprites left is not drawn: `NGGraphicGetDropped()` counts these.
  `NGSpriteBatchPush()` draws single tiles, for particles.
- `rig.h`: figures made of jointed parts, limbs that reach for a point, ropes.
- `scaler3d.h`: sprites placed in a 3D world, sorted and scaled by distance.
- `flipbook.h`: long pre-rendered animations.

### debug.h - Where Does the Time Go?

```c
NGDebugSetEnabled(1);
NGProfileBegin(0, "ENEMIES");
update_enemies();
NGProfileEnd(0);
NGDebugDrawHUD(2);                      // Lines per frame, sprites per line, late frames
NGDebugDrawProfile(4);                  // One row for each zone
NGDebugDrawBoxes(actor, NG_BOX_HURT | NG_BOX_HIT);
```

A frame has 264 scanlines. Beyond that it comes late.

### Debug Builds

`make clean && make mame NG_DEBUG=1` turns on `NG_LOG()` and `NG_ASSERT()`
(`ng_log.h`). The engine then also reports what it has run out of, such as actors or
sprites, and an error of the program shows a crash screen with the registers and the
callers instead of starting over. This turns their addresses into lines:

```bash
m68k-elf-addr2line -f -e build/mygame.elf 1A2C
```

### visual.h - Asset Structures

Assets are defined in `assets.yaml` and generate `progear_assets.h`:

```yaml
visual_assets:
  - name: player
    source: assets/player.png
    frame_size: [32, 32]
    trim: true                          # Leave out the empty border of each frame
    animations:
      idle: { frames: [0], speed: 1, loop: true }
      walk: { frames: [0, 1, 2, 3], speed: 4, loop: true }
```

Generated code:

```c
extern const NGVisualAsset NGVisualAsset_player;
#define NGPAL_PLAYER 16  // Assigned by the tool. Sprites have the palettes 16 to 255
```

Backgrounds can have hundreds of colors, and pictures can have hit boxes, normal maps and
animations that the video chip runs by itself. [tools](../tools/) has all settings.

## Animation Example

```c
static u8 is_moving = 0;

for (;;) {
    NGEngineFrameStart();

    u8 moving = 0;
    if (NGInputHeld(NG_PLAYER_1, NG_BTN_LEFT)) {
        NGActorMove(player, FIX(-2), 0);
        NGActorSetHFlip(player, 1);
        moving = 1;
    }
    if (NGInputHeld(NG_PLAYER_1, NG_BTN_RIGHT)) {
        NGActorMove(player, FIX(2), 0);
        NGActorSetHFlip(player, 0);
        moving = 1;
    }

    if (moving != is_moving) {
        is_moving = moving;
        NGActorSetAnimByName(player, moving ? "walk" : "idle");
    }

    NGEngineFrameEnd();
}
```

## Camera Tracking Example

```c
// Setup
NGCameraTrackActor(player);
NGCameraSetDeadzone(80, 40);        // Don't move until player near edge
NGCameraSetFollowSpeed(FIX(0.12));  // Smooth follow
NGCameraSetBounds(level_width, level_height);  // Don't show outside level

// The camera now automatically follows the player each frame
```

## See Also

- [HAL Documentation](../hal/) - Low-level hardware access
- [Demo Projects](../demos/) - Working examples
- [Asset Pipeline](../tools/) - How to define assets
