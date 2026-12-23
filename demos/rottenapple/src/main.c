/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Rotten Apple: Ninth Avenue, New York, 1986. This is the course of the game. See game.h. */

#include "game.h"
#include "effects.h"
#include "foes.h"
#include "game_hud.h"
#include "hero.h"
#include "stage.h"
#include "world.h"

Game game;

NG_SAVE_DATA static u32 best_score;

void NGSaveDefaults(void) {
    best_score = 20000;
}

u16 Random(void) {
    static u16 state = 0x1986;
    state ^= (u16)(state << 7);
    state ^= (u16)(state >> 9);
    state ^= (u16)(state << 8);
    return state;
}

/* === Acts === */

static const char *const story = NG_TEXT_PAL_5
    "LOU" NG_TEXT_PAL_0 "\nI am not a super hero. I am the super. Number 418, Ninth Avenue: "
    "boiler, pipes, garbage.\f" NG_TEXT_PAL_5 "LOU" NG_TEXT_PAL_0
    "\nThe new landlord wants everybody out by tonight. He sent his boys to ask.\f" NG_TEXT_PAL_5
    "LOU" NG_TEXT_PAL_0 "\nSo now I take out the garbage.";

static const char *const demand = NG_TEXT_PAL_5
    "THE LANDLORD" NG_TEXT_PAL_0 "\nLou! You are late with the rent. And I own this street, "
    "the lot, and your teeth.";

static const char *const ending =
    NG_TEXT_PAL_5 "LOU" NG_TEXT_PAL_0 "\nHeat goes back on tonight. Hot water too.\f" NG_TEXT_PAL_5
                  "LOU" NG_TEXT_PAL_0 "\nAnd the rent?\nPaid in full.";

void GameSetAct(u8 act) {
    game.act = act;
    game.act_frames = 0;
    switch (act) {
        case ACT_TITLE:
            HudShow(0);
            HudTalk(0);
            HudHint(0);
            FoesClear();
            HeroReset(84);
            StageReset();
            HudReset();
            WorldSetZoom(NG_CAM_SCALE_100, 16);
            WorldLookAt(160, 1);
            HudShowTitle(1);
            NGMusicStop();
            NGSongPlay(NGSONG_AVENUE);
            NGArcadeSetMode(NG_ARCADE_DEMO);
            NGArcadeAcceptStart(NG_ARCADE_P1);
            break;
        case ACT_INTRO:
            HudHint(0);
            HudShowTitle(0);
            HudReset();
            game.lives = (u8)NGSoftDipGet(NG_SOFT_DIP_LIVES);
            NGArcadeSetMode(NG_ARCADE_GAME);
            NGArcadeAcceptStart(0);
            NGSfxPlay(NGSFX_SELECT);
            break;
        case ACT_STREET:
            HudShow(1);
            HudShowText("CLEAN IT UP!", 90);
            HudHint("A HIT  B JUMP  C PARRY/ROLL  D GRAB");
            break;
        case ACT_BOSS_INTRO:
            NGMusicFadeOut(50);
            break;
        case ACT_BOSS:
            HudShowText("RENT IS DUE!", 100);
            break;
        case ACT_CLEAR:
            NGMusicFadeOut(40);
            break;
        case ACT_GAME_OVER:
            HudShowText("GAME OVER", 600);
            NGMusicFadeOut(60);
            NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE);
            NGArcadeAcceptStart(NG_ARCADE_P1);
            break;
        default:
            break;
    }
}

static void update_title(void) {
    if ((game.act_frames & 63) == 40)
        HudHint(NGArcadeGetCredits(0) || !NGSystemIsMVS() ? "PRESS START" : "INSERT COIN");
    else if ((game.act_frames & 63) == 20)
        HudHint(0);
    if (NGArcadeGetStarted() || NGInputPressed(NG_PLAYER_1, NG_BTN_START))
        GameSetAct(ACT_INTRO);
}

/* Returns 1 when everything is said */
static u8 update_talk(void) {
    if (NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B))
        HudNextPage();
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START))
        HudTalk(0);
    return !HudIsTalking();
}

static void update_intro(void) {
    if (game.act_frames < 40)
        return;
    if (game.act_frames == 40)
        HudTalk(story);
    else if (update_talk())
        GameSetAct(ACT_STREET);
}

static void update_boss_intro(void) {
    static u8 talked;
    if (game.act_frames == 1)
        talked = 0;
    if (!StageUpdateArrival())
        return;
    if (!talked) {
        talked = 1;
        HudTalk(demand);
        NGSongPlay(NGSONG_LANDLORD);
        NGMusicFadeIn(20);
    } else if (update_talk()) {
        GameSetAct(ACT_BOSS);
    }
}

static void update_clear(void) {
    u16 t = game.act_frames;
    if (t == 90) {
        HeroWin();
        HudShowText("PAID IN FULL!", 170);
        NGSongPlay(NGSONG_AVENUE);
        NGMusicFadeIn(60);
        NGSfxPlayPriority(NGSFX_REGISTER, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    }
    if (t < 270)
        return;
    if (t == 270) {
        HudTalk(ending);
        return;
    }
    if (HudIsTalking()) {
        game.act_frames = 271;
        if (update_talk()) {
            HudAddScore((u16)(hero.f.life * 50));
            HudAddScore((u16)(HudGetMaxCombo() * 100));
            HudBreakCombo();
            if (game.score > best_score) {
                best_score = game.score;
                NGSaveCommit();
            }
            char text[41];
            NGTextFormat(text, sizeof(text), "BEST COMBO %u   BEST SCORE %lu", HudGetMaxCombo(),
                         (unsigned long)best_score);
            HudHint(text);
        }
        return;
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START) || t > 900)
        GameSetAct(ACT_TITLE);
}

static u8 lost_to_boss;

static void update_game_over(void) {
    u16 left = (u16)(600 - game.act_frames);
    if (game.act_frames > 60 && game.act_frames % 60 == 0) {
        char text[24];
        NGTextFormat(text, sizeof(text), "START TO CONTINUE  %u", left / 60);
        HudHint(text);
        NGSfxPlay(NGSFX_TICK);
    }
    u8 again = NGArcadeGetStarted() || NGInputPressed(NG_PLAYER_1, NG_BTN_START);
    if (game.act_frames > 30 && again) {
        HudHint(0);
        HudHideText();
        NGArcadeAcceptStart(0);
        game.lives = (u8)NGSoftDipGet(NG_SOFT_DIP_LIVES);
        HudShowLives();
        HeroReturn();
        game.act = lost_to_boss ? ACT_BOSS : ACT_STREET;
        NGSongPlay(lost_to_boss ? NGSONG_LANDLORD : NGSONG_AVENUE);
        NGMusicFadeIn(20);
        return;
    }
    if (left == 0) {
        HudHint(0);
        NGArcadeSetPlayer(0, NG_PLAYER_GAME_OVER);
        GameSetAct(ACT_TITLE);
    }
}

/* He is down, and has no life left */
static void check_life(void) {
    if (hero.f.life > 0 || hero.f.state != ST_LIE || hero.f.timer < 50)
        return;
    if (game.lives > 1) {
        game.lives--;
        HudShowLives();
        HeroReturn();
        return;
    }
    lost_to_boss = game.act == ACT_BOSS;
    GameSetAct(ACT_GAME_OVER);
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
        case ACT_STREET:
            if (game.act_frames == 420)
                HudHint(0);
            check_life();
            if (game.act == ACT_STREET && StageUpdateStreet())
                GameSetAct(ACT_BOSS_INTRO);
            break;
        case ACT_BOSS_INTRO:
            update_boss_intro();
            break;
        case ACT_BOSS:
            check_life();
            if (boss && boss->f.life <= 0) {
                GameSetAct(ACT_CLEAR);
                FoesGiveUp();
            }
            break;
        case ACT_CLEAR:
            update_clear();
            break;
        default:
            update_game_over();
            break;
    }
}

/* === The picture follows the fight === */

static void look_at_fight(void) {
    s16 x = FighterX(&hero.f);
    if (game.act == ACT_TITLE || game.act == ACT_INTRO) {
        WorldLookAt(x, 0);
        return;
    }
    if (game.act == ACT_BOSS_INTRO) {
        WorldLookAt(1900, 0);
        WorldSetZoom(ZOOM_FAR, 1);
        return;
    }
    /* Between Lou and those around him */
    s16 low = x, high = x;
    for (u8 i = 0; i < FOES; i++) {
        const Fighter *f = &foes[i].f;
        s16 at = FighterX(f);
        if (f->state == ST_GONE || f->life <= 0 || Distance(at, x) > 300)
            continue;
        if (at < low)
            low = at;
        if (at > high)
            high = at;
    }
    s16 middle = (s16)((low + high) >> 1);
    /* The camera stands still during most of a fight. When it has to go, then all the way */
    static s16 goal;
    static u8 follows;
    s16 best = (s16)(((x + middle) >> 1) + (hero.f.left ? -14 : 14));
    s16 off = Distance(goal, best);
    if (off > (FoesCount() ? 44 : 20))
        follows = 1;
    else if (off < 3)
        follows = 0;
    if (follows)
        goal = best;
    WorldLookAt(goal, 0);

    /* Slowly further away when they are spread out, and closer again. Grapples and heavy
     * blows have their own idea of it */
    if (game.slow || hero.f.state >= ST_HOLD)
        return;
    s16 spread = (s16)(high - low);
    u16 scale = NG_CAM_SCALE_100;
    if (boss)
        scale = ZOOM_FAR; /* All of him, and his sign */
    else if (spread > 180)
        scale = ZOOM_FIGHT;
    /* No nervous changes */
    static u16 last_scale = NG_CAM_SCALE_100;
    static u8 wait;
    if (scale != last_scale && ++wait < 50)
        return;
    wait = 0;
    last_scale = scale;
    WorldSetZoom(scale, 1);
}

/* === All of it === */

enum { ZONE_WORLD, ZONE_ACTION, ZONE_HUD };

static void update_action(void) {
    hero.controlled = GameIsAction();
    HeroReadButtons();
    if (game.freeze) {
        game.freeze--;
        return;
    }
    if (game.slow) {
        game.slow--;
        if (game.slow & 1)
            return;
    }
    HeroUpdate();
    FoesUpdate();
}

/* One after the other: the shape of a body in four lights is the most expensive thing here.
 * Those who were hit are white for a moment, which is cheap and can not wait */
static void light_fighters(void) {
    static u8 turn;
    u8 done = 0;
    for (u8 i = 0; i <= FOES; i++) {
        Fighter *f = i < FOES ? &foes[i].f : &hero.f;
        if (f->flash)
            FighterUpdateLight(f);
    }
    if (WorldIsBusy() && (game.frame & 1))
        return;
    for (u8 i = 0; i <= FOES && !done; i++) {
        turn = (u8)(turn < FOES ? turn + 1 : 0);
        Fighter *f = turn < FOES ? &foes[turn].f : &hero.f;
        if (f->state != ST_GONE && !f->flash) {
            FighterUpdateLight(f);
            done = 1;
        }
    }
}

/* What stands around does not move, and so its light may be late */
static void light_things(void) {
    if (!(game.frame & 1))
        return;
    if (game.frame & 6)
        WorldLightThings();
    else
        StageLightThings();
}

static void update_game(void) {
    game.frame++;
    update_act();
    look_at_fight();
    NGProfileBegin(ZONE_WORLD, "WORLD");
    WorldUpdate();
    NGProfileEnd(ZONE_WORLD);
    NGProfileBegin(ZONE_ACTION, "ACTION");
    update_action();
    light_fighters();
    light_things();
    StageUpdateThings();
    EffectsUpdate();
    NGProfileEnd(ZONE_ACTION);
    NGProfileBegin(ZONE_HUD, "HUD");
    HudUpdate();
    NGProfileEnd(ZONE_HUD);
}

int main(void) {
    static const NGEngineLimits limits = {.actors = 84, .graphics = 104};
    NGEngineInitWith(&limits);
    /* Everything lives as long as the game, in one arena */
    NGArenaSystemConfigure(0, 512);

    /* Five layers of city need many sprites. 380 in all */
    static const NGSpriteBands bands = {
        .background = 128,
        .world = 66,
        .entity = 128,
        .batch = 26,
        .foreground = 0,
        .ui = 32,
    };
    NGGraphicSetBands(&bands);

    game.difficulty = (u8)NGSoftDipGet(NG_SOFT_DIP_DIFFICULTY);
    HeroInit();
    FoesInit();
    WorldInit();
    EffectsInit();
    HudInit();
    StageInit();
    GameSetAct(ACT_TITLE);

    for (;;) {
        NGEngineFrameStart();
        if (NGInputPressed(NG_PLAYER_1, NG_BTN_START) && GameIsAction()) {
            if (NGEngineIsPaused()) {
                NGEngineResume();
                NGMusicResume();
                HudHint(0);
            } else {
                NGEnginePause();
                NGMusicPause();
                HudHint("PAUSE");
            }
        }
        if (!NGEngineIsPaused())
            update_game();
        NGEngineFrameEnd();
    }
}
