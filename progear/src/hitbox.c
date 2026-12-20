/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <hitbox.h>
#include <ng_math.h>

#include "sdk_internal.h"

#define HIT_SET_BYTES ((NG_ACTOR_MAX + 7) / 8)

static u8 g_hit_set[NG_ACTOR_MAX][HIT_SET_BYTES];

/* ============================================================
 * Box resolution
 * ============================================================ */

static u8 frame_boxes_for(NGActorHandle actor, const NGVisualAsset **out_asset,
                          const NGFrameBoxes **out_fb) {
    const NGVisualAsset *asset = _NGActorGetAsset(actor);
    if (!asset || !asset->boxes || !asset->frame_boxes)
        return 0;

    u16 frame = _NGActorGetAbsoluteFrame(actor);
    if (frame >= asset->frame_count)
        return 0;

    *out_asset = asset;
    *out_fb = &asset->frame_boxes[frame];
    return 1;
}

u8 NGActorHasBox(NGActorHandle actor, u8 kinds) {
    const NGVisualAsset *asset;
    const NGFrameBoxes *fb;
    if (!frame_boxes_for(actor, &asset, &fb))
        return 0;
    return (fb->kinds & kinds) ? 1 : 0;
}

u8 NGActorBoxCount(NGActorHandle actor, u8 kinds) {
    const NGVisualAsset *asset;
    const NGFrameBoxes *fb;
    if (!frame_boxes_for(actor, &asset, &fb))
        return 0;
    if (!(fb->kinds & kinds))
        return 0;

    u8 n = 0;
    for (u8 i = 0; i < fb->box_count; i++) {
        if (asset->boxes[fb->first_box + i].kind & kinds)
            n++;
    }
    return n;
}

typedef struct {
    const NGVisualAsset *asset;
    const NGFrameBoxes *fb;
    s16 origin_x;
    s16 origin_y;
    s16 width_px;
    s16 height_px;
    u8 h_flip;
    u8 v_flip;
} ActorBoxCtx;

static u8 init_box_ctx(NGActorHandle actor, u8 kinds, ActorBoxCtx *ctx) {
    if (!frame_boxes_for(actor, &ctx->asset, &ctx->fb))
        return 0;
    if (!(ctx->fb->kinds & kinds))
        return 0;

    NGPoint anchor = NGActorGetAnchorPixels(actor);
    ctx->origin_x = (s16)(FIX_INT(NGActorGetX(actor)) - anchor.x);
    ctx->origin_y = (s16)(FIX_INT(NGActorGetY(actor)) - anchor.y);
    ctx->width_px = (s16)ctx->asset->width_pixels;
    ctx->height_px = (s16)ctx->asset->height_pixels;
    ctx->h_flip = _NGActorGetHFlip(actor);
    ctx->v_flip = _NGActorGetVFlip(actor);
    return 1;
}

static inline void resolve_box_ctx(const ActorBoxCtx *ctx, const NGBox *b, NGRect *out) {
    s16 local_x = ctx->h_flip ? (s16)(ctx->width_px - b->x - (s16)b->w) : b->x;
    s16 local_y = ctx->v_flip ? (s16)(ctx->height_px - b->y - (s16)b->h) : b->y;
    out->x = (s16)(ctx->origin_x + local_x);
    out->y = (s16)(ctx->origin_y + local_y);
    out->w = b->w;
    out->h = b->h;
}

u8 NGActorGetBox(NGActorHandle actor, u8 kinds, u8 index, NGRect *out) {
    ActorBoxCtx ctx;
    if (!out || !init_box_ctx(actor, kinds, &ctx))
        return 0;

    const NGBox *boxes = &ctx.asset->boxes[ctx.fb->first_box];
    u8 count = ctx.fb->box_count;
    u8 seen = 0;
    for (u8 i = 0; i < count; i++) {
        if (!(boxes[i].kind & kinds))
            continue;
        if (seen == index) {
            resolve_box_ctx(&ctx, &boxes[i], out);
            return 1;
        }
        seen++;
    }
    return 0;
}

u16 NGActorGetAnimFrame(NGActorHandle actor) {
    return _NGActorGetAnimFrame(actor);
}

/* ============================================================
 * Overlap
 * ============================================================ */

u8 NGRectOverlap(const NGRect *a, const NGRect *b, NGRect *out) {
    s16 ax2 = (s16)(a->x + (s16)a->w);
    s16 ay2 = (s16)(a->y + (s16)a->h);
    s16 bx2 = (s16)(b->x + (s16)b->w);
    s16 by2 = (s16)(b->y + (s16)b->h);

    if (a->x >= bx2 || b->x >= ax2 || a->y >= by2 || b->y >= ay2)
        return 0;

    if (out) {
        s16 x1 = a->x > b->x ? a->x : b->x;
        s16 y1 = a->y > b->y ? a->y : b->y;
        s16 x2 = ax2 < bx2 ? ax2 : bx2;
        s16 y2 = ay2 < by2 ? ay2 : by2;
        out->x = x1;
        out->y = y1;
        out->w = (u16)(x2 - x1);
        out->h = (u16)(y2 - y1);
    }
    return 1;
}

u8 NGActorOverlap(NGActorHandle a, u8 kinds_a, NGActorHandle b, u8 kinds_b, NGRect *out) {
    ActorBoxCtx ctx_a, ctx_b;
    if (!init_box_ctx(a, kinds_a, &ctx_a) || !init_box_ctx(b, kinds_b, &ctx_b))
        return 0;

    const NGBox *boxes_a = &ctx_a.asset->boxes[ctx_a.fb->first_box];
    const NGBox *boxes_b = &ctx_b.asset->boxes[ctx_b.fb->first_box];
    u8 count_a = ctx_a.fb->box_count;
    u8 count_b = ctx_b.fb->box_count;

    NGRect ra, rb;
    for (u8 i = 0; i < count_a; i++) {
        if (!(boxes_a[i].kind & kinds_a))
            continue;
        resolve_box_ctx(&ctx_a, &boxes_a[i], &ra);
        for (u8 j = 0; j < count_b; j++) {
            if (!(boxes_b[j].kind & kinds_b))
                continue;
            resolve_box_ctx(&ctx_b, &boxes_b[j], &rb);
            if (NGRectOverlap(&ra, &rb, out))
                return 1;
        }
    }
    return 0;
}

/* ============================================================
 * Strikes
 * ============================================================ */

static u8 hit_set_test(u8 atk_slot, u8 def_slot) {
    return (u8)((g_hit_set[atk_slot][def_slot >> 3] >> (def_slot & 7)) & 1u);
}

static void hit_set_mark(u8 atk_slot, u8 def_slot) {
    g_hit_set[atk_slot][def_slot >> 3] |= (u8)(1u << (def_slot & 7));
}

void NGCombatBeginAttack(NGActorHandle attacker) {
    if (!NGActorIsValid(attacker))
        return;
    u8 slot = NGHandleIndex(attacker);
    for (u8 i = 0; i < HIT_SET_BYTES; i++) {
        g_hit_set[slot][i] = 0;
    }
}

void NGCombatClearPair(NGActorHandle attacker, NGActorHandle defender) {
    if (!NGActorIsValid(attacker) || !NGActorIsValid(defender))
        return;
    u8 atk_slot = NGHandleIndex(attacker);
    u8 def_slot = NGHandleIndex(defender);
    g_hit_set[atk_slot][def_slot >> 3] &= (u8) ~(1u << (def_slot & 7));
}

static u8 strike_against_ctx(const ActorBoxCtx *atk_ctx, const ActorBoxCtx *def_ctx, u8 kind,
                             NGHit *hit) {
    const NGBox *atk_boxes = &atk_ctx->asset->boxes[atk_ctx->fb->first_box];
    const NGBox *def_boxes = &def_ctx->asset->boxes[def_ctx->fb->first_box];
    u8 atk_count = atk_ctx->fb->box_count;
    u8 def_count = def_ctx->fb->box_count;

    NGRect ra, rb, ov;
    for (u8 i = 0; i < atk_count; i++) {
        if (!(atk_boxes[i].kind & NG_BOX_HIT))
            continue;
        resolve_box_ctx(atk_ctx, &atk_boxes[i], &ra);
        for (u8 j = 0; j < def_count; j++) {
            if (!(def_boxes[j].kind & kind))
                continue;
            resolve_box_ctx(def_ctx, &def_boxes[j], &rb);
            if (!NGRectOverlap(&ra, &rb, &ov))
                continue;
            if (hit) {
                hit->overlap = ov;
                hit->contact_x = (s16)(ov.x + (s16)(ov.w >> 1));
                hit->contact_y = (s16)(ov.y + (s16)(ov.h >> 1));
                hit->defender_kind = kind;
            }
            return 1;
        }
    }
    return 0;
}

NGStrikeResult NGCombatStrikeEx(NGActorHandle attacker, NGActorHandle defender, s16 z_tolerance,
                                NGHit *out) {
    if (!NGActorIsValid(attacker) || !NGActorIsValid(defender) || attacker == defender)
        return NG_STRIKE_NONE;

    if (z_tolerance > 0) {
        s16 dy = (s16)(FIX_INT(NGActorGetY(attacker)) - FIX_INT(NGActorGetY(defender)));
        if (dy < 0)
            dy = (s16)-dy;
        if (dy > z_tolerance)
            return NG_STRIKE_NONE;
    }

    u8 atk_slot = NGHandleIndex(attacker);
    u8 def_slot = NGHandleIndex(defender);

    if (hit_set_test(atk_slot, def_slot))
        return NG_STRIKE_NONE;

    ActorBoxCtx atk_ctx, def_ctx;
    if (!init_box_ctx(attacker, NG_BOX_HIT, &atk_ctx))
        return NG_STRIKE_NONE;
    if (!init_box_ctx(defender, NG_BOX_GUARD | NG_BOX_HURT, &def_ctx))
        return NG_STRIKE_NONE;

    if ((def_ctx.fb->kinds & NG_BOX_GUARD) &&
        strike_against_ctx(&atk_ctx, &def_ctx, NG_BOX_GUARD, out)) {
        hit_set_mark(atk_slot, def_slot);
        return NG_STRIKE_GUARD;
    }

    if ((def_ctx.fb->kinds & NG_BOX_HURT) &&
        strike_against_ctx(&atk_ctx, &def_ctx, NG_BOX_HURT, out)) {
        hit_set_mark(atk_slot, def_slot);
        return NG_STRIKE_HIT;
    }

    return NG_STRIKE_NONE;
}

NGStrikeResult NGCombatStrike(NGActorHandle attacker, NGActorHandle defender, NGHit *out) {
    return NGCombatStrikeEx(attacker, defender, 0, out);
}
