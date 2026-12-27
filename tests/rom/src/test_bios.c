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

#define COIN     'N'
#define START_P1 'S'
#define START_P2 'T'

#define HEADER_LONG(address) (*(const vu32 *)(address))
#define HEADER_WORD(address) (*(const vu16 *)(address))

NG_SAVE_DATA static struct {
    u32 score;
    u16 games;
    char name[6];
} save;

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
            return 0; /* Game over */

        case 2:
            rt_case("saved data comes back, and credits lead to the title");
            RT_CHECK_EQ(save.score, 70000);
            RT_CHECK_EQ(save.games, 1);
            RT_CHECK_EQ(NGArcadeIsTitle(), 1);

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
            rt_press(COIN);
            rt_press(COIN);
            RT_CHECK_EQ(NGArcadeGetCoins(), 2);
            RT_CHECK_EQ(NGArcadeGetCoins(), 0);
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
                NGSaveCommit();
                rt_press(COIN);
                RT_CHECK(0); /* The system ROM starts the game again */
            }
            RT_CHECK_EQ(save.games, 2);
            RT_CHECK_EQ(NGArcadeGetCredits(0), 1);
            RT_CHECK_EQ(NGBiosUseCredit(), 1);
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
