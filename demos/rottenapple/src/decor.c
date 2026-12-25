/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* See decor.h */

#include "decor.h"
#include "place.h"
#include "world.h"

static struct {
    NGActorHandle actor;
    NGLitHandle light;
    s16 x;
} decors[DECORS];
static u8 decor_count;

NGActorHandle LookCreate(const Look *look, s16 x, s16 y, u8 palette, NGLitHandle *light) {
    const NGVisualAsset *asset = look->asset;
    NGActorHandle a = NGActorCreate(asset);
    NGActorSetAnchorPixels(a, (s16)(asset->width_pixels >> 1), (s16)(asset->height_pixels - 3));
    NGActorAddToScene(a, FIX(x), FIX(y), NGSceneGroundZ(y));
    if (asset->anim_count)
        NGActorSetAnim(a, 0);
    if (!palette)
        palette = asset->palette;
    NGActorSetPalette(a, palette);
    NGLitHandle lit = NGLitCreate(&world_light, look->material, palette);
    NGLitFollow(lit, a, 0, (s16) - (asset->height_pixels >> 1));
    NGLitSetGlow(lit, look->shines);
    *light = lit;
    return a;
}

NGActorHandle PlainCreate(const NGVisualAsset *asset, u8 from_middle, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    s16 height = (s16)asset->height_pixels;
    NGActorSetAnchorPixels(a, (s16)(asset->width_pixels >> 1),
                           (s16)(from_middle ? height >> 1 : height - 3));
    NGActorAddToScene(a, FIX(-300), 0, z);
    return a;
}

u8 BrokenTubeUpdate(BrokenTube *tube, u8 bright) {
    if (--tube->wait)
        return bright;
    if (!tube->tries) {
        tube->tries = (u8)RandomBetween(2, 6);
        tube->wait = (u16)RandomBetween(20, 90);
        return TUBE_OFF;
    }
    if (bright > TUBE_OFF) {
        tube->wait = (u16)RandomBetween(2, 14);
        return TUBE_OFF;
    }
    tube->tries--;
    tube->wait = tube->tries ? (u16)RandomBetween(1, 4) : (u16)RandomBetween(40, 260);
    return tube->tries ? 11 : 16;
}

void DecorCreate(const Decor *list, u8 count) {
    decor_count = count;
    for (u8 i = 0; i < count; i++) {
        decors[i].x = list[i].x;
        decors[i].actor =
            LookCreate(list[i].look, list[i].x, list[i].y, list[i].palette, &decors[i].light);
        if (list[i].frame)
            NGActorSetFrame(decors[i].actor, list[i].frame);
        NGActorSetVisible(decors[i].actor, WorldIsNear(list[i].x));
    }
}

NGActorHandle DecorActor(u8 number) {
    return decors[number].actor;
}

NGLitHandle DecorLight(u8 number) {
    return decors[number].light;
}

void DecorUpdate(void) {
    u8 next = (u8)(game.frame % DECORS);
    if (next < decor_count)
        NGActorSetVisible(decors[next].actor, WorldIsNear(decors[next].x));
}

void PasserInit(Passer *p, const Look *const *looks, u8 count, s16 y, u16 wait) {
    p->looks = looks;
    p->count = count;
    p->who = 0;
    p->y = y;
    p->wait = wait;
}

void PasserUpdate(Passer *p, u8 not_him, u16 min_wait, u16 max_wait) {
    if (p->wait) {
        if (--p->wait)
            return;
        u8 left = Random() & 1;
        p->who = (u8)RandomBetween(0, (s16)(p->count - 1));
        if (p->who == not_him && ++p->who == p->count)
            p->who = 0;
        p->actor = LookCreate(p->looks[p->who], 0, p->y, 0, &p->light);
        NGActorSetDepthFromY(p->actor, 1);
        NGActorSetHFlip(p->actor, left);
        p->x = FIX(left ? view.right + 50 : view.left - 50);
        p->speed = left ? FIX(-1.15) : FIX(1.15);
    }
    p->x += p->speed;
    s16 x = FIX_INT(p->x);
    if (x < view.left - 60 || x > view.right + 60) {
        NGLitDestroy(p->light);
        NGActorDestroy(p->actor);
        p->wait = (u16)RandomBetween((s16)min_wait, (s16)max_wait);
        return;
    }
    NGActorSetPos(p->actor, p->x, FIX(p->y));
}
