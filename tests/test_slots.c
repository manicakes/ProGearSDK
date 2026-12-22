/**
 * Host tests for the assignment of hardware sprites to graphics.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../progear/src/graphic_slots.h"

static int g_failures = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                     \
        }                                                                     \
    } while (0)

static u8 at_start;

/* Assign and check what must always hold. Returns the sprites that moved. */
static int assign(NGSlot *s, int n, int begin, int end, int expect_dropped) {
    NGSlot before[NG_SLOTS_MAX];
    memcpy(before, s, sizeof(before[0]) * (size_t)n);
    int dropped = _NGSlotsAssign(s, (u8)n, (u16)begin, (u16)end, at_start);
    if (expect_dropped >= 0)
        CHECK(dropped == expect_dropped);

    int at = begin, moved = 0, missing = 0;
    for (int i = 0; i < n; i++) {
        if (s[i].first == 0) {
            missing++;
            continue;
        }
        CHECK(s[i].cols == before[i].cols);
        CHECK(s[i].first >= at);
        at = s[i].first + s[i].cols;
        CHECK(at <= end);
        if (before[i].first && before[i].first != s[i].first)
            moved += s[i].cols;
    }
    CHECK(missing == dropped);
    return moved;
}

static void test_simple_cases(void) {
    NGSlot s[8] = {{0, 4}, {0, 2}, {0, 4}};
    CHECK(assign(s, 3, 100, 200, 0) == 0);
    CHECK(s[0].first > 110 && s[2].first + 4 < 190); /* room on both sides */
    CHECK(assign(s, 3, 100, 200, 0) == 0);           /* nothing changes */

    /* A new graphic at the back or the front moves nobody */
    NGSlot back[4] = {{0, 6}, s[0], s[1], s[2]};
    CHECK(assign(back, 4, 100, 200, 0) == 0);
    NGSlot front[4] = {s[0], s[1], s[2], {0, 6}};
    CHECK(assign(front, 4, 100, 200, 0) == 0);

    /* In the middle it moves the side with fewer sprites */
    NGSlot middle[4] = {s[0], {0, 3}, s[1], s[2]};
    CHECK(assign(middle, 4, 100, 200, 0) == 4);

    /* Two neighbours swap: the smaller one moves */
    NGSlot swap[3] = {s[1], s[0], s[2]};
    CHECK(assign(swap, 3, 100, 200, 0) == 2);

    /* One leaves and comes back between the others: the hole is still there */
    NGSlot hole[3] = {s[0], {0, 2}, s[2]};
    CHECK(assign(hole, 3, 100, 200, 0) == 0);
    CHECK(hole[1].first == s[1].first);

    /* The front graphic goes to the back: only it moves */
    NGSlot jump[3] = {s[2], s[0], s[1]};
    CHECK(assign(jump, 3, 100, 200, 0) == 4);
}

/* The far layers of a background never move, whatever comes and goes in front of them */
static void test_background(void) {
    at_start = 1;
    NGSlot s[5] = {{0, 21}, {0, 21}, {0, 29}};
    CHECK(assign(s, 3, 1, 125, 0) == 0);
    CHECK(s[0].first == 1 && s[2].first + 29 == 72);

    s[3] = (NGSlot){0, 29}; /* a train */
    CHECK(assign(s, 4, 1, 125, 0) == 0);
    NGSlot lot[5] = {s[0], s[1], s[2], {0, 24}, s[3]};
    CHECK(assign(lot, 5, 1, 125, 0) == 29); /* only the train makes room */
    CHECK(lot[0].first == 1 && lot[4].first + 29 == 125);
    at_start = 0;
}

static void test_full_band(void) {
    /* Exactly full, with the holes in the wrong places */
    NGSlot s[4] = {{102, 2}, {0, 4}, {106, 2}, {110, 2}};
    assign(s, 4, 100, 110, 0);

    /* Too much: the newcomer goes without, then gets its turn */
    NGSlot t[3] = {{100, 4}, {0, 4}, {104, 4}};
    CHECK(assign(t, 3, 100, 110, 1) == 0);
    CHECK(t[1].first == 0);
    NGSlot u[2] = {t[0], {0, 4}};
    CHECK(assign(u, 2, 100, 110, 0) == 0);
    CHECK(u[1].first != 0);

    /* Wider than the band */
    NGSlot w[1] = {{0, 20}};
    assign(w, 1, 100, 110, 1);
}

static void test_random(void) {
    srand(7);
    long moved = 0, frames = 0;
    for (int round = 0; round < 300; round++) {
        NGSlot s[NG_SLOTS_MAX];
        int n = 0;
        int begin = 1 + rand() % 200, end = begin + 20 + rand() % 150;
        for (int frame = 0; frame < 60; frame++) {
            int total = 0;
            for (int i = 0; i < n; i++)
                total += s[i].cols;
            switch (rand() % 4) {
                case 0: /* appear */
                    if (n < 60) {
                        int at = rand() % (n + 1);
                        memmove(&s[at + 1], &s[at], sizeof(s[0]) * (size_t)(n - at));
                        s[at] = (NGSlot){0, (u8)(1 + rand() % 8)};
                        total += s[at].cols;
                        n++;
                    }
                    break;
                case 1: /* disappear */
                    if (n) {
                        int at = rand() % n;
                        total -= s[at].cols;
                        n--;
                        memmove(&s[at], &s[at + 1], sizeof(s[0]) * (size_t)(n - at));
                    }
                    break;
                case 2: /* pass a neighbour */
                    if (n > 1) {
                        int at = rand() % (n - 1);
                        NGSlot t = s[at];
                        s[at] = s[at + 1];
                        s[at + 1] = t;
                    }
                    break;
                default: /* all change places */
                    for (int i = n - 1; i > 0; i--) {
                        int j = rand() % (i + 1);
                        NGSlot t = s[i];
                        s[i] = s[j];
                        s[j] = t;
                    }
            }
            u8 cols[NG_SLOTS_MAX];
            for (int i = 0; i < n; i++)
                cols[i] = s[i].cols;
            moved += assign(s, n, begin, end, total <= end - begin ? 0 : -1);
            frames++;
            for (int i = 0; i < n; i++)
                s[i].cols = cols[i]; /* cleared for the ones without room */
        }
    }
    printf("test_slots: %.1f sprites moved per random change\n", (double)moved / (double)frames);
}

int main(void) {
    test_simple_cases();
    test_background();
    test_full_band();
    test_random();
    if (g_failures) {
        fprintf(stderr, "FAILED: %d\n", g_failures);
        return 1;
    }
    printf("PASS: test_slots\n");
    return 0;
}
