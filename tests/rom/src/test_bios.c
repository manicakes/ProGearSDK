/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The cartridge header and everything done together with the system ROM. The game
 * gives control back several times, and hal/bios/bios.s starts it again each time. */

#include "rt.h"

/* See bios.s */
#define RETURNS         (*(vu8 *)0x10FFED)
#define SYSTEM_IO_CALLS (*(vu16 *)0x10FFF8)
#define USER_MODE       (*(vu8 *)0x10FDAF)
#define COUNTRY         (*(vu8 *)0x10FD83)
#define TITLE_TIMER     (*(vu8 *)0x10FDDA)
#define DEMO_SOUND      (*(vu8 *)0xD00046)

#define COIN     'N'
#define COIN_2   'M' /* In the other slot */
#define START_P1 'S'
#define START_P2 'T'

#define HEADER_LONG(address) (*(const vu32 *)(address))
#define HEADER_WORD(address) (*(const vu16 *)(address))

NG_SAVE_DATA static struct {
    u32 score;
    u16 games;
    char name[6];
    u32 sounds;
} save;

static NGCredits credits;

/* Samples that have started so far, also before the system ROM started the program again */
static u16 sounds(void) {
    u16 all = 0;
    for (u8 channel = 0; channel < 6; channel++) {
        u16 started = rt_ym(2, channel);
        if (started != 0xFFFF)
            all = (u16)(all + started);
    }
    return all;
}

/* The credits on the screen */
static void check_credits(const char *text) {
    NGCreditsUpdate(&credits);
    rt_frames(2);
    u8 ok = 1;
    for (u8 i = 0; i < NG_CREDITS_WIDTH; i++) {
        u16 at = (u16)(0x7000 + ((NG_FIX_SAFE_RIGHT + 1 - NG_CREDITS_WIDTH + i) << 5) +
                       NG_FIX_SAFE_BOTTOM);
        u16 letter = (u16)(NGTextGetFont() + (u8)text[i]);
        ok &= (rt_vram_read(at) & 0xFFF) == letter;
    }
    RT_CHECK(ok);
}

static u8 defaults_calls;
static u16 initialized = 1234;
static u16 zeroed[8];

void NGSaveDefaults(void) {
    defaults_calls++;
    save.score = 50000;
    save.name[0] = 'A';
}

static void test_variables(void) {
    rt_case("variables are as new at every start");
    RT_CHECK_EQ(initialized, 1234);
    u16 sum = 0;
    for (u8 i = 0; i < 8; i++)
        sum |= zeroed[i];
    RT_CHECK_EQ(sum, 0);
    initialized = 1;
    zeroed[3] = 1;
}

static void test_header(void) {
    rt_case("cartridge header");
    RT_CHECK_EQ(HEADER_WORD(0x108), 0x9999);
    RT_CHECK(HEADER_LONG(0x10A) >= 0x20000 && HEADER_LONG(0x10A) <= 0x100000);
    RT_CHECK_EQ(HEADER_LONG(0x10A) & 0x1FFFF, 0);
    RT_CHECK_EQ(HEADER_LONG(0x10E), 0x100000);
    RT_CHECK_EQ(HEADER_WORD(0x112), 28 + sizeof(save));
    const char *title = (const char *)HEADER_LONG(0x116);
    RT_CHECK(title[0] == 'R' && title[7] == 'T' && title[15] == ' ');
}

static void test_soft_dips(void) {
    rt_case("soft DIPs");
    RT_CHECK_EQ(NGSoftDipGet(NG_SOFT_DIP_TIME_LIMIT), 90);
    RT_CHECK_EQ(NGSoftDipGet(NG_SOFT_DIP_LIVES), 3);
    RT_CHECK_EQ(NGSoftDipGet(NG_SOFT_DIP_CONTINUES), 100);
    RT_CHECK_EQ(NGSoftDipGet(NG_SOFT_DIP_DIFFICULTY), 1);
    RT_CHECK_EQ(NGSoftDipGet(NG_SOFT_DIP_DEMO_SOUND), 1);
}

static void test_system(void) {
    rt_case("system");
    RT_CHECK_EQ(NGSystemIsMVS(), 1);
    RT_CHECK_EQ(NGSystemGetCountry(), 2);
    NGRtcTime t;
    RT_CHECK(NGRtcRead(&t));
    RT_CHECK_EQ(t.year, 26);
    RT_CHECK_EQ(t.month, 12);
    RT_CHECK_EQ(t.day, 22);
    RT_CHECK_EQ(t.weekday, 2);
    RT_CHECK_EQ(t.hour, 23);
    RT_CHECK_EQ(t.minute, 59);
    RT_CHECK_EQ(t.second, 58);
    RT_CHECK_EQ(NGDipFreePlay(), 0);

    rt_case("SYSTEM_IO runs once per frame, after the uploads");
    rt_frames(1);
    u16 before = SYSTEM_IO_CALLS;
    rt_frames(10);
    RT_CHECK_EQ(SYSTEM_IO_CALLS - before, 10);
    for (u8 i = 0; i < 10; i++)
        NGWaitVBlank(); /* A loop without the engine: every second one is late */
    RT_CHECK(SYSTEM_IO_CALLS - before >= 15);
    u32 end = NGGetFrameCount() + 10;
    before = SYSTEM_IO_CALLS;
    while (NGGetFrameCount() < end) { /* A calculation that takes many frames */
    }
    RT_CHECK(SYSTEM_IO_CALLS - before >= 9);
}

static void test_no_arcade(void) {
    rt_case("a game that knows nothing of coins is left alone");
    RT_CHECK_EQ(USER_MODE, NG_ARCADE_GAME);
    rt_press(COIN);
    rt_press(START_P1);
    RT_CHECK_EQ(NGArcadeGetStarted(), 0);
    RT_CHECK_EQ(NGArcadeGetCredits(0), 1);
}

/* A credit is there, and the program runs like a game */
static void test_starts(void) {
    rt_case("a game for one takes one credit, whoever starts it");
    check_credits("CREDIT 01");
    rt_press(COIN_2); /* Both slots count together */
    check_credits("CREDIT 02");
    RT_CHECK_EQ(NGArcadeCanStart(), NG_ARCADE_P1);
    NGArcadeSetMode(NG_ARCADE_DEMO);
    NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2 | NG_ARCADE_ONE);
    rt_press(START_P2); /* On the title this is a game for two */
    RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P1);
    check_credits("CREDIT 01");
    NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE);
    rt_press(START_P1); /* Nobody was asked again */
    RT_CHECK_EQ(NGArcadeGetStarted(), 0);
    check_credits("CREDIT 01");

    rt_case("the title starts by itself after a while");
    NGArcadeSetPlayer(0, NG_PLAYER_NONE);
    NGArcadeSetMode(NG_ARCADE_DEMO);
    NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2 | NG_ARCADE_ONE);
    NGArcadeGetStartTimer();
    TITLE_TIMER = 0x12;
    RT_CHECK_EQ(NGArcadeGetStartTimer(), 12);
    TITLE_TIMER = 0x02;
    rt_frames(50);
    RT_CHECK_EQ(NGArcadeGetStarted(), 0);
    rt_frames(80);
    RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P1);
    RT_CHECK_EQ(USER_MODE, NG_ARCADE_GAME);
    RT_CHECK_EQ(NGArcadeGetStartTimer(), 0);
    check_credits("CREDIT 00");
    RT_CHECK_EQ(NGArcadeCanStart(), 0);

    rt_case("each player has credits, as in the USA");
    COUNTRY = 1;
    rt_press(COIN_2);
    RT_CHECK_EQ(NGArcadeGetCredits(0), 0);
    RT_CHECK_EQ(NGArcadeGetCredits(1), 1);
    RT_CHECK_EQ(NGArcadeCanStart(), NG_ARCADE_P2);
    check_credits("CREDIT 01");
    NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE);
    NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2 | NG_ARCADE_ONE);
    rt_press(START_P1); /* Has not paid */
    RT_CHECK_EQ(NGArcadeGetStarted(), 0);
    rt_press(START_P2);
    RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P2);
    RT_CHECK_EQ(NGArcadeGetCredits(1), 0);
    COUNTRY = 2;

    rt_case("free play");
    rt_dip(NG_DIP_FREE_PLAY, 1);
    RT_CHECK_EQ(NGDipFreePlay(), 1);
    RT_CHECK_EQ(NGArcadeCanStart(), NG_ARCADE_P1 | NG_ARCADE_P2);
    check_credits("FREE PLAY");
    NGArcadeSetMode(NG_ARCADE_DEMO);
    NGArcadeAcceptStart(NG_ARCADE_P1);
    NGArcadeSetPlayer(0, NG_PLAYER_NONE);
    rt_press(START_P1);
    RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P1);
    rt_dip(NG_DIP_FREE_PLAY, 0);
    check_credits("CREDIT 00");

    rt_case("the operator's setting for sound in the attract mode");
    RT_CHECK_EQ(NGArcadeDemoSound(), 1);
    NGSramUnlock();
    DEMO_SOUND = 1;
    RT_CHECK_EQ(NGArcadeDemoSound(), 0);
    DEMO_SOUND = 0;
    NGSramLock();
}

static void test_card(void) {
    rt_case("memory card");
    u16 slots = 1;
    RT_CHECK_EQ(NGSaveFromCard(0), NG_CARD_UNFORMATTED);
    RT_CHECK_EQ(NGMemcardIsFormatted(), 0);
    RT_CHECK_EQ(NGMemcardFormat(), NG_CARD_OK);
    RT_CHECK_EQ(NGMemcardIsFormatted(), 1);
    RT_CHECK_EQ(NGSaveFromCard(3), NG_CARD_NOT_FOUND);

    save.score = 111;
    RT_CHECK_EQ(NGSaveToCard(3, "ROM TEST  STAGE 1"), NG_CARD_OK);
    save.score = 222;
    RT_CHECK_EQ(NGSaveToCard(5, "ROM TEST  STAGE 2"), NG_CARD_OK);
    RT_CHECK_EQ(NGMemcardFind(&slots), NG_CARD_OK);
    RT_CHECK_EQ(slots, 1 << 3 | 1 << 5);
    RT_CHECK_EQ(NGSaveFromCard(3), NG_CARD_OK);
    RT_CHECK_EQ(save.score, 111);

    char title[NG_CARD_TITLE_LEN] __attribute__((aligned(2)));
    RT_CHECK_EQ(NGMemcardLoad(5, title, sizeof(title)), NG_CARD_OK);
    RT_CHECK(title[0] == 'R' && title[16] == '2' && title[19] == ' ');

    /* Something that is not from this version of the game */
    static u16 other[40];
    RT_CHECK_EQ(NGMemcardSave(7, other, sizeof(other)), NG_CARD_OK);
    RT_CHECK_EQ(NGSaveFromCard(7), NG_CARD_NOT_FOUND);
    RT_CHECK_EQ(save.score, 111);

    RT_CHECK_EQ(NGMemcardDelete(3), NG_CARD_OK);
    RT_CHECK_EQ(NGSaveFromCard(3), NG_CARD_NOT_FOUND);
    RT_CHECK_EQ(NGMemcardLoad(16, title, 2), NG_CARD_NOT_FOUND);
}

int main(void) {
    NGEngineInit();
    NGArcadeSetCoinSound(NGSFX_KICK);
    NGCreditsInit(&credits, NG_ARCADE_P1 | NG_ARCADE_P2,
                  NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_BOTTOM), 0);
    test_variables();

    switch (RETURNS) {
        case 1:
            rt_case("new save data has its defaults");
            RT_CHECK_EQ(defaults_calls, 0); /* They were set by the start before */
            RT_CHECK_EQ(save.score, 50000);
            RT_CHECK_EQ(save.name[0], 'A');
            RT_CHECK_EQ(save.name[1], 0);
            test_header();
            test_soft_dips();
            test_system();
            test_no_arcade();
            save.score = 70000;
            save.games = 1;
            save.sounds = sounds();
            RT_CHECK_EQ(save.sounds, 1);
            return 0; /* Game over */

        case 2:
            rt_case("saved data comes back, and credits lead to the title");
            RT_CHECK_EQ(save.score, 70000);
            RT_CHECK_EQ(save.games, 1);
            RT_CHECK_EQ(NGArcadeIsTitle(), 1);
            rt_frames(10);
            RT_CHECK_EQ(sounds(), save.sounds); /* No coin has fallen */

            NGArcadeSetMode(NG_ARCADE_DEMO);
            NGArcadeAcceptStart(NG_ARCADE_P1);
            rt_press(START_P2); /* Not wanted */
            RT_CHECK_EQ(NGArcadeGetStarted(), 0);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 1);
            rt_press(START_P1);
            RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P1);
            RT_CHECK_EQ(NGArcadeGetStarted(), 0);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 0);
            RT_CHECK_EQ(USER_MODE, NG_ARCADE_GAME);

            rt_case("coins during the game, and a continue");
            RT_CHECK_EQ(NGArcadeGetCoins(), 0);
            NGAudioSetVolume(0); /* That does not count for coins */
            rt_press(COIN);
            RT_CHECK_EQ(rt_ym(1, 1), 0x3F);
            NGAudioSetVolume(15);
            rt_press(COIN);
            RT_CHECK_EQ(NGArcadeGetCoins(), 2);
            RT_CHECK_EQ(NGArcadeGetCoins(), 0);
            RT_CHECK_EQ(sounds(), save.sounds + 2);
            rt_press(START_P1); /* Plays already */
            RT_CHECK_EQ(NGArcadeGetStarted(), 0);
            NGArcadeSetPlayer(0, NG_PLAYER_CONTINUE);
            rt_press(START_P1);
            RT_CHECK_EQ(NGArcadeGetStarted(), NG_ARCADE_P1);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 1);
            RT_CHECK_EQ(NGBiosUseCredit(), 1);
            RT_CHECK_EQ(NGBiosUseCredit(), 0);

            rt_case("credits are counted in tens and ones");
            for (u8 i = 0; i < 10; i++)
                rt_press(COIN);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 10);
            RT_CHECK_EQ(NGBiosUseCredit(), 1);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 9);
            while (NGBiosUseCredit()) {}
            RT_CHECK_EQ(NGArcadeGetCredits(0), 0);
            NGArcadeGetCoins();
            NGArcadeEnd();

        case 3:
            if (!NGArcadeIsTitle()) {
                rt_case("a coin in the attract mode leads to the title");
                NGArcadeSetMode(NG_ARCADE_DEMO);
                save.games = 2;
                save.sounds = sounds();
                NGSaveCommit();
                rt_press(COIN);
                RT_CHECK(0); /* The system ROM starts the game again */
            }
            RT_CHECK_EQ(save.games, 2);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 1);
            rt_frames(10);
            RT_CHECK_EQ(sounds(), save.sounds + 1); /* It is heard here */
            test_starts();
            test_card();

            save.score = 666; /* A defect in the backup RAM */
            NGInterruptDisable();
            __asm__ volatile("jmp 0xC00444.l" : : : "memory");
            __builtin_unreachable();

        case 4:
            rt_case("damaged data is replaced by the defaults");
            RT_CHECK_EQ(defaults_calls, 1);
            RT_CHECK_EQ(save.score, 50000);
            RT_CHECK_EQ(save.games, 0);
            save.score = 80000;
            return 0;

        case 5: /* Off and on again */
            NGInterruptDisable();
            __asm__ volatile("jmp 0xC00402.l" : : : "memory");
            __builtin_unreachable();

        default:
            rt_case("save data is still there the next time");
            RT_CHECK_EQ(RETURNS, 0);
            RT_CHECK_EQ(defaults_calls, 0);
            RT_CHECK_EQ(save.score, 80000);
            rt_done();
    }
}
