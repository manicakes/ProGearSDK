/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What stands and drives in the street is lit in the same way as people. Headlights and embers
 * are not: they are what the light comes from. */

#include "shade.h"
#include "world.h"

void ShadeInit(Shade *s, const NGDynLightMaterial *material, u8 palette, u8 shines) {
    s->material = material;
    s->palette = palette;
    s->shines = shines;
    NGDynLightPrepMaterial(material, &s->light);
    s->light.bucket_count = (u8)(NG_DYNLIGHT_BUCKETS - shines);
}

void ShadeUpdate(const Shade *s, s16 x, s16 y, u8 left) {
    NGColor *colors = NGPalQueueAlloc(s->palette);
    if (!colors)
        return;
    NGDynLightComputePreppedFlipped(&world_light, &s->light, x, y, left, 0, colors);
    colors[0] = NG_COLOR_REFERENCE;
    for (u8 i = (u8)(NG_DYNLIGHT_BUCKETS - s->shines); i < NG_DYNLIGHT_BUCKETS; i++) {
        const NGDynLightBucket *c = &s->material->buckets[i];
        colors[i + 1] = NG_RGB(c->r, c->g, c->b);
    }
}
