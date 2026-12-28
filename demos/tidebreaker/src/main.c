/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Tidebreaker, everything that the SDK can do in one scene: a train at sea, the evening,
 * drones, and then the Leviathan. This is the course of the game. See game.h. */

#include "game.h"
#include "boss.h"
#include "effects.h"
#include "foes.h"
#include "hero.h"
#include "game_hud.h"
#include "world.h"

Game game;

NG_SAVE_DATA static u32 best_score;

void NGSaveDefaults(void) {
    best_score = 10000;
}

u16 Random(void) {
    static u16 state = 0x5EED;
    state ^= (u16)(state << 7);
    state ^= (u16)(state >> 9);
    state ^= (u16)(state << 8);
    return state;
}

/* === Menu === */

enum { MENU_RESUME, MENU_SKY, MENU_RAIN, MENU_BOSS, MENU_PROFILE, MENU_RESTART };

static NGMenuHandle menu;
static u8 menu_open;
static const char *const sky_names[SKY_COUNT] = {"SKY: SUNSET", "SKY: DUSK", "SKY: STORM",
                                                 "SKY: DAWN"};

static void name_items(void) {
    NGMenuSetItemText(menu, MENU_SKY, sky_names[WorldGetSky() % SKY_COUNT]);
    NGMenuSetItemText(menu, MENU_RAIN, game.weather ? "RAIN: ON" : "RAIN: OFF");
    NGMenuSetItemText(menu, MENU_PROFILE, game.show_profile ? "PROFILER: ON" : "PROFILER: OFF");
}

static void create_menu(void) {
    menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGMenuSetTitle(menu, "TIDEBREAKER");
    NGMenuAddItem(menu, "RESUME");
    NGMenuAddItem(menu, "SKY");
    NGMenuAddItem(menu, "RAIN");
    NGMenuAddItem(menu, "CALL THE BOSS");
    NGMenuAddItem(menu, "PROFILER");
    NGMenuAddItem(menu, "RESTART");
    NGMenuSetDefaultSounds(menu);
    NGEngineSetActiveMenu(menu);
    menu_open = 0;
}

static void open_menu(void) {
    HudHideText(); /* Its sprites are needed for the menu */
    name_items();
    NGMenuShow(menu);
    NGEnginePause();
    NGMusicPause();
    menu_open = 1;
}

static void close_menu(void) {
    NGMenuHide(menu);
    NGEngineResume();
    NGMusicResume();
    menu_open = 0;
    HudRedraw();
}

static void set_rain(u8 on) {
    game.weather = on;
    WorldSetRain(on);
}

static void update_menu(void) {
    if (NGMenuCancelled(menu) || NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        close_menu();
        return;
    }
    if (!NGMenuConfirmed(menu))
        return;
    switch (NGMenuGetSelection(menu)) {
        case MENU_SKY:
            WorldSetSky((u8)((WorldGetSky() + 1) % SKY_COUNT), 0);
            name_items();
            break;
        case MENU_RAIN:
            set_rain(!game.weather);
            name_items();
            break;
        case MENU_PROFILE:
            game.show_profile ^= 1;
            NGDebugSetEnabled(game.show_profile);
            NGFixClear(0, 9, 40, 18);
            name_items();
            break;
        case MENU_BOSS:
            close_menu();
            if (game.act == ACT_DRONES)
                GameSetAct(ACT_WARNING);
            break;
        case MENU_RESTART:
            close_menu();
            GameSetAct(ACT_TITLE);
            break;
        default:
            close_menu();
            break;
    }
}

/* === Acts === */

static const char *const briefing = NG_TEXT_PAL_5
    "CONTROL" NG_TEXT_PAL_0 "\nThe night train is on the sea bridge, and "
    "something follows it. Keep the roof clear until it is across.\f" NG_TEXT_PAL_5
    "YOU" NG_TEXT_PAL_0 "\nA to shoot, hold it for a charge. B to jump, twice in "
    "the air. C to dash, also into crates.\f" NG_TEXT_PAL_5 "CONTROL" NG_TEXT_PAL_0
    "\nAnd D breaks the tide, once your gauge is full. " NG_TEXT_PAL_4 "Here they come!";

static const char *const ending =
    NG_TEXT_PAL_5 "CONTROL" NG_TEXT_PAL_0 "\nIt is gone. The bridge holds, and the train will "
                  "be on time.\nLook up. The sun rises.";

void GameSetAct(u8 act) {
    game.act = act;
    game.act_frames = 0;
    switch (act) {
        case ACT_TITLE:
            HudShow(0);
            HudTalk(0);
            HudShowBoss(0);
            FoesReset();
            BossReset();
            HeroReset();
            HudReset();
            WorldSetSky(SKY_SUNSET, 0);
            WorldSetOpenSea(0, 1);
            set_rain(0);
            WorldSetZoom(NG_CAM_SCALE_100);
            WorldLookAt(FIX(170), 1);
            HudShowTitle(1);
            NGMusicStop();
            NGSongPlay(NGSONG_TIDEBREAKER);
            NGArcadeSetMode(NG_ARCADE_DEMO);
            NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_ONE);
            break;
        case ACT_INTRO:
            HudHint(0);
            HudShowTitle(0);
            FoesDestroyAll();
            hero.energy = 0;
            hero.dash = 0;
            HudReset();
            NGArcadeSetMode(NG_ARCADE_GAME);
            NGArcadeAcceptStart(0);
            NGSfxPlay(NGSFX_BLAST);
            WorldFlash(20, 20, 24, 12);
            break;
        case ACT_DRONES:
            HudShow(1);
            HudShowText("HOLD THE ROOF", 90);
            FoesStartWaves();
            break;
        case ACT_WARNING:
            FoesDestroyAll();
            NGMusicFadeOut(60);
            WorldSetOpenSea(1, 0);
            WorldSetSky(SKY_STORM, 240);
            break;
        case ACT_BOSS:
            BossEmerge();
            HudShowBoss(1);
            break;
        case ACT_VICTORY:
            HudShowBoss(0);
            hero.won = 1;
            WorldSetSky(SKY_DAWN, 300);
            WorldSetOpenSea(0, 0);
            set_rain(0);
            WorldSetZoom(NG_CAM_SCALE_100);
            NGSongPlay(NGSONG_TIDEBREAKER);
            NGMusicFadeIn(90);
            break;
        case ACT_GAME_OVER:
            NGMusicFadeOut(60);
            HudShowText("GAME OVER", 240);
            NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE);
            NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_ONE);
            break;
        default:
            break;
    }
}

static void update_title(void) {
    /* Something to look at for those who only watch */
    if (game.act_frames % 420 == 200)
        FoesSpawnDrone(DRONE_BOMBER, (game.act_frames & 512) ? -1 : 1, 120);
    u8 seconds = NGArcadeGetStartTimer(); /* Until this starts by itself */
    if ((game.act_frames & 63) == 40) {
        char text[20] = "INSERT COIN";
        if (NGArcadeCanStart() & NG_ARCADE_P1)
            NGTextFormat(text, sizeof(text), seconds ? "PRESS START  %02u" : "PRESS START",
                         seconds);
        HudHint(text);
    } else if ((game.act_frames & 63) == 20)
        HudHint(0);
    if (NGArcadeGetStarted() || NGInputPressed(NG_PLAYER_1, NG_BTN_START))
        GameSetAct(ACT_INTRO);
}

static void update_intro(void) {
    if (game.act_frames == 40)
        HudTalk(briefing);
    if (game.act_frames < 40)
        return;
    if (NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B))
        HudNextPage();
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START))
        HudTalk(0);
    if (!HudIsTalking())
        GameSetAct(ACT_DRONES);
}

static void update_warning(void) {
    u16 t = game.act_frames;
    if (t == 100 || t == 150 || t == 200)
        NGSfxPlayPriority(NGSFX_ALARM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    if (t == 100)
        HudShowText("WARNING!", 140);
    if (t == 150)
        set_rain(1);
    if (t == 180) {
        WorldSetZoom(NG_CAM_SCALE_75);
        NGSongPlay(NGSONG_LEVIATHAN);
    }
    if (t == 240)
        WorldLightning(150);
    if (t == 270)
        GameSetAct(ACT_BOSS);
}

static void update_boss_act(void) {
    /* The storm */
    if (WorldGetSky() == SKY_STORM && (game.act_frames & 127) == 90 && (Random() & 1))
        WorldLightning(RandomBetween(20, 240));
    /* Help for those who need it */
    if (game.act_frames % 900 == 899)
        FoesDropPickup(FIX(ARENA_X + RandomBetween(-120, 120)), FIX(WorldTop() + 30));
    if (game.act_frames % 1100 == 500)
        FoesSpawnDrone(DRONE_BOMBER, (Random() & 1) ? 1 : -1, 60);
    if (BossIsDead())
        GameSetAct(ACT_VICTORY);
}

static void update_victory(void) {
    u16 t = game.act_frames;
    if (t == 100)
        HudShowText("SEA CLEAR!", 150);
    if (t == 270)
        HudTalk(ending);
    if (t < 270)
        return;
    if (HudIsTalking()) {
        if (NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B | NG_BTN_START))
            HudNextPage();
        if (!HudIsTalking()) {
            u32 bonus = NGMulu16(hero.life, 2000) + NGMulu16(HudGetMaxCombo(), 100);
            game.score += bonus;
            HudBreakCombo();
            HudAddScore(0);
            if (game.score > best_score) {
                best_score = game.score;
                NGSaveCommit();
            }
            char text[41];
            NGTextFormat(text, sizeof(text), "BONUS %lu   BEST %lu", (unsigned long)bonus,
                         (unsigned long)best_score);
            HudHint(text);
            game.act_frames = 300;
        }
        return;
    }
    if (t > 320 && (NGInputPressed(NG_PLAYER_1, NG_BTN_START) || t > 1500)) {
        HudHint(0);
        GameSetAct(ACT_TITLE);
    }
}

static void update_game_over(void) {
    static u8 fought_boss;
    if (game.act_frames == 1)
        fought_boss = BossIsHere();
    u16 left = (u16)(600 - game.act_frames);
    if (game.act_frames > 60 && game.act_frames % 60 == 0) {
        char text[32];
        NGTextFormat(text, sizeof(text), "%s TO CONTINUE  %u",
                     (NGArcadeCanStart() & NG_ARCADE_P1) ? "START" : "INSERT COIN", left / 60);
        HudHint(text);
        NGSfxPlay(NGSFX_TICK);
    }
    u8 again = NGArcadeGetStarted() || NGInputPressed(NG_PLAYER_1, NG_BTN_START);
    if (game.act_frames > 30 && again) {
        HudHint(0);
        HudHideText();
        NGArcadeAcceptStart(0);
        hero.life = hero.max_life;
        hero.energy = HERO_ENERGY;
        hero.safe = 150;
        game.act = fought_boss ? ACT_BOSS : ACT_DRONES;
        NGSongPlay(fought_boss ? NGSONG_LEVIATHAN : NGSONG_TIDEBREAKER);
        return;
    }
    if (left == 0) {
        HudHint(0);
        NGArcadeSetPlayer(0, NG_PLAYER_GAME_OVER);
        GameSetAct(ACT_TITLE);
    }
}

static void update_act(void) {
    game.act_frames++;
    switch (game.act) {
        case ACT_TITLE:
            update_title();
            break;
        case ACT_INTRO:
            update_intro();
            break;
        case ACT_DRONES:
            if (FoesUpdateWaves())
                GameSetAct(ACT_WARNING);
            break;
        case ACT_WARNING:
            update_warning();
            break;
        case ACT_BOSS:
            update_boss_act();
            break;
        case ACT_VICTORY:
            update_victory();
            break;
        default:
            update_game_over();
            break;
    }
    if (GameIsAction() && !hero.life && hero.grounded)
        GameSetAct(ACT_GAME_OVER);
}

/* === The game === */

enum { ZONE_WORLD, ZONE_HERO, ZONE_FOES, ZONE_BOSS, ZONE_EFFECTS, ZONE_HUD };

static void look_at_action(void) {
    if (game.act == ACT_BOSS || (game.act == ACT_WARNING && game.act_frames > 120) ||
        game.act == ACT_VICTORY) {
        WorldLookAt(FIX(ARENA_X), 0);
        return;
    }
    if (game.act != ACT_TITLE)
        WorldLookAt(hero.x + (hero.left ? FIX(-36) : FIX(36)), 0);
}

static void update_action(void) {
    if (game.freeze) {
        game.freeze--;
        return;
    }
    hero.controlled = GameIsAction() || game.act == ACT_TITLE;
    NGProfileBegin(ZONE_HERO, "HERO");
    HeroUpdate();
    NGProfileEnd(ZONE_HERO);
    NGProfileBegin(ZONE_FOES, "FOES");
    FoesUpdate();
    NGProfileEnd(ZONE_FOES);
    NGProfileBegin(ZONE_BOSS, "BOSS");
    BossUpdate();
    NGProfileEnd(ZONE_BOSS);
}

static void update_game(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START) && GameIsAction()) {
        open_menu();
        return;
    }
    game.frame++;
    /* Asking the sound CPU takes a while, and 30 times per second is often enough */
    if (game.frame & 1)
        NGAudioPollBeat(&game.beat);
    else
        game.beat.beat_edge = game.beat.bar_edge = 0;
    update_act();
    look_at_action();
    NGProfileBegin(ZONE_WORLD, "WORLD");
    WorldUpdate();
    NGProfileEnd(ZONE_WORLD);
    update_action();
    HeroDrawScarf();
    NGProfileBegin(ZONE_EFFECTS, "EFFECTS");
    EffectsUpdate();
    NGProfileEnd(ZONE_EFFECTS);
    NGProfileBegin(ZONE_HUD, "HUD");
    HudUpdate();
    NGProfileEnd(ZONE_HUD);
    if (game.show_profile)
        NGDebugDrawProfile(9);
}

int main(void) {
    /* The pools have many actors, most of them hidden */
    static const NGEngineLimits limits = {.actors = 76, .graphics = 100};
    NGEngineInitWith(&limits);
    NGArcadeSetCoinSound(NGSFX_PICKUP);
    /* Everything lives as long as the game, in one arena */
    NGArenaSystemConfigure(0, 512);

    /* The sea and the city need many sprites behind the train. 380 in all */
    static const NGSpriteBands bands = {
        .background = 150,
        .world = 44,
        .entity = 100,
        .batch = 30,
        .foreground = 24,
        .ui = 32,
    };
    NGGraphicSetBands(&bands);

    game.difficulty = (u8)NGSoftDipGet(NG_SOFT_DIP_DIFFICULTY);
    WorldInit();
    HeroInit();
    EffectsInit();
    FoesInit();
    BossInit();
    HudInit();
    create_menu();
    GameSetAct(ACT_TITLE);

    for (;;) {
        NGEngineFrameStart();
        NGMenuUpdate(menu); /* Also while it leaves the picture */
        if (menu_open)
            update_menu();
        else
            update_game();
        NGEngineFrameEnd();
    }
}
