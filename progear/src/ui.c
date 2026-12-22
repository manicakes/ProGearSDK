/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ui.h>
#include <actor.h>
#include <ng_input.h>
#include <ng_fix.h>
#include <scene.h>
#include <ng_palette.h>
#include <lighting.h>
#include <ng_audio.h>
#include <graphic.h>
#include <visual.h>

#define MENU_ITEM_HEIGHT     8
#define MENU_TEXT_OFFSET_X   3
#define MENU_TEXT_OFFSET_Y   2
#define MENU_TITLE_OFFSET_Y  3
#define MENU_CURSOR_OFFSET_X -14
#define MENU_CURSOR_OFFSET_Y -4

#define PANEL_MIN_ROWS    7
#define PANEL_TOP_ROWS    1
#define PANEL_BOTTOM_ROWS 1

#define MENU_HIDDEN_OFFSET_FIX FIX(-120.0)

#define MENU_BLINK_COUNT  3
#define MENU_BLINK_FRAMES 4
#define MENU_DIM_FRAMES   8

#define CURSOR_BOUNCE_SPEED     3
#define CURSOR_BOUNCE_AMPLITUDE 2

typedef struct NGMenu {
    const NGVisualAsset *panel_asset;
    const NGVisualAsset *cursor_asset;
    u8 fix_mode; /* 1 = zero-sprite Fix-layer box menu, 0 = sprite 9-slice panel */

    NGGraphic *panel_graphic;
    u8 panel_height_pixels;

    NGActorHandle cursor_actor;

    s16 viewport_x;
    s16 viewport_y;

    NGSpring panel_y_spring;
    NGSpring cursor_y_spring;

    const char *title;
    const char *items[NG_MENU_MAX_ITEMS];
    u8 item_selectable[NG_MENU_MAX_ITEMS];
    u8 item_count;

    u8 selection;
    u8 selection_lost; /* The items were replaced: select the first one */
    u8 confirmed;
    u8 cancelled;

    u8 visible;
    u8 showing;
    u8 text_visible;
    u8 text_dirty;

    /* Exact last-drawn Fix-layer bounding box for leak-free clearing */
    u8 drawn_x;
    u8 drawn_y;
    u8 drawn_w;
    u8 drawn_h;

    u8 blink_count;
    u8 blink_timer;
    u8 blink_on;

    u8 bounce_phase;

    u8 normal_pal;
    u8 selected_pal;

    u8 dim_amount;
    u8 dim_timer; /* Frames until the background is bright again */
    u8 use_hw_shadow;
    u8 hw_shadow_active;
    u8 player_mask;
    u8 panel_pal;
    u8 cursor_pal;
    NGLightingLayerHandle dim_layer;

    u8 sfx_move;
    u8 sfx_select;
} NGMenu;

static u8 menu_str_len(const char *s) {
    if (!s)
        return 0;
    u8 n = 0;
    while (n < NG_FIX_WIDTH && s[n])
        n++;
    return n;
}

static u8 calc_menu_content_width(const NGMenu *menu) {
    u8 max_w = menu_str_len(menu->title);
    for (u8 i = 0; i < menu->item_count; i++) {
        u8 len = menu_str_len(menu->items[i]);
        if (len > max_w)
            max_w = len;
    }
    if (max_w < 8)
        max_w = 8;
    return max_w;
}

static u8 menu_input_pressed(const NGMenu *menu, u16 btn) {
    if ((menu->player_mask & NG_MENU_PLAYER_1) && NGInputPressed(NG_PLAYER_1, btn))
        return 1;
    if ((menu->player_mask & NG_MENU_PLAYER_2) && NGInputPressed(NG_PLAYER_2, btn))
        return 1;
    return 0;
}

// Get Y position for a menu item, accounting for fix layer's 2-tile visible offset
static s16 get_item_y_offset(u8 index) {
    return (s16)((MENU_TITLE_OFFSET_Y + MENU_TEXT_OFFSET_Y + index) * 8 - (NG_FIX_VISIBLE_TOP * 8));
}

static u8 find_first_selectable(NGMenu *menu) {
    for (u8 i = 0; i < menu->item_count; i++) {
        if (menu->item_selectable[i])
            return i;
    }
    return 0;
}

static void reset_selection(NGMenu *menu) {
    menu->selection_lost = 0;
    menu->selection = find_first_selectable(menu);

    s16 offset = get_item_y_offset(menu->selection) + MENU_CURSOR_OFFSET_Y;
    NGSpringSnap(&menu->cursor_y_spring, FIX(offset));
    NGSpringSetTarget(&menu->cursor_y_spring, FIX(offset));
}

static u8 find_next_selectable(NGMenu *menu, u8 current) {
    for (u8 i = current + 1; i < menu->item_count; i++) {
        if (menu->item_selectable[i])
            return i;
    }
    return current;
}

static u8 find_prev_selectable(NGMenu *menu, u8 current) {
    if (current == 0)
        return current;
    for (u8 i = current - 1;; i--) {
        if (menu->item_selectable[i])
            return i;
        if (i == 0)
            break;
    }
    return current;
}

static void clear_menu_text(NGMenu *menu) {
    if (menu->drawn_w > 0 && menu->drawn_h > 0) {
        NGFixClear(menu->drawn_x, menu->drawn_y, menu->drawn_w, menu->drawn_h);
        menu->drawn_w = 0;
        menu->drawn_h = 0;
    }
}

static void draw_menu_text(NGMenu *menu) {
    u8 content_w = calc_menu_content_width(menu);

    if (menu->fix_mode) {
        /* Zero-sprite Fix-layer panel: border + padded interior + '>' cursor */
        u8 box_w = (u8)(content_w + 6); /* border + space + '>' + space + text + space + border */
        if (box_w > (NG_FIX_SAFE_RIGHT - NG_FIX_SAFE_LEFT + 1)) {
            box_w = (u8)(NG_FIX_SAFE_RIGHT - NG_FIX_SAFE_LEFT + 1);
        }
        u8 box_h = (u8)(menu->item_count + (menu->title ? 5 : 3));
        if (box_h > (NG_FIX_SAFE_BOTTOM - NG_FIX_SAFE_TOP + 1)) {
            box_h = (u8)(NG_FIX_SAFE_BOTTOM - NG_FIX_SAFE_TOP + 1);
        }

        s16 bx = (s16)(menu->viewport_x / 8);
        s16 by = (s16)(menu->viewport_y / 8 + NG_FIX_VISIBLE_TOP);
        if (bx < NG_FIX_SAFE_LEFT)
            bx = NG_FIX_SAFE_LEFT;
        if (by < NG_FIX_SAFE_TOP)
            by = NG_FIX_SAFE_TOP;
        if (bx + box_w > NG_FIX_WIDTH)
            bx = (s16)(NG_FIX_WIDTH - box_w);
        if (by + box_h > NG_FIX_VISIBLE_BOTTOM + 1)
            by = (s16)(NG_FIX_VISIBLE_BOTTOM + 1 - box_h);

        /* Clear old footprint if box size or position moved */
        if (menu->drawn_w > 0 && (menu->drawn_x != (u8)bx || menu->drawn_y != (u8)by ||
                                  menu->drawn_w != box_w || menu->drawn_h != box_h)) {
            clear_menu_text(menu);
        }

        NGFixDrawBox((u8)bx, (u8)by, box_w, box_h, menu->normal_pal);
        menu->drawn_x = (u8)bx;
        menu->drawn_y = (u8)by;
        menu->drawn_w = box_w;
        menu->drawn_h = box_h;

        u8 text_x = (u8)(bx + 4);
        u8 cursor_x = (u8)(bx + 2);
        u8 row_y = (u8)(by + 1);

        if (menu->title) {
            NGTextPrint(NGFixLayoutXY((u8)(bx + 2), row_y), menu->normal_pal, menu->title);
            row_y = (u8)(row_y + 2);
        }

        for (u8 i = 0; i < menu->item_count; i++) {
            u8 item_y = (u8)(row_y + i);
            if (item_y >= (u8)(by + box_h - 1))
                break;

            if (i == menu->selection && menu->item_selectable[i]) {
                NGTextPrint(NGFixLayoutXY(cursor_x, item_y), menu->selected_pal, ">");
            } else {
                NGFixClear(cursor_x, item_y, 1, 1);
            }

            u8 item_len = menu_str_len(menu->items[i]);
            if (i == menu->selection && menu->blink_count > 0 && !menu->blink_on) {
                NGFixClear(text_x, item_y, item_len ? item_len : 1, 1);
            } else {
                u8 pal = (i == menu->selection && menu->item_selectable[i]) ? menu->selected_pal
                                                                            : menu->normal_pal;
                NGTextPrint(NGFixLayoutXY(text_x, item_y), pal, menu->items[i]);
            }
        }
        return;
    }

    /* Sprite-panel mode: Fix text overlaid on 9-slice sprite panel */
    s16 fix_x = menu->viewport_x / 8 + MENU_TEXT_OFFSET_X;
    s16 fix_y = menu->viewport_y / 8 + MENU_TITLE_OFFSET_Y;

    u8 clear_x = (fix_x > 0) ? (u8)(fix_x - 1) : 0;
    u8 clear_y = (fix_y >= 0) ? (u8)fix_y : 0;
    u8 clear_w = (u8)(content_w + 2);
    if ((u16)clear_x + clear_w > NG_FIX_WIDTH) {
        clear_w = (u8)(NG_FIX_WIDTH - clear_x);
    }
    u8 clear_h = (u8)(menu->item_count + MENU_TEXT_OFFSET_Y);

    /* Clear any prior area that exceeded the new text footprint */
    if (menu->drawn_w > 0 && (menu->drawn_x != clear_x || menu->drawn_y != clear_y ||
                              menu->drawn_w > clear_w || menu->drawn_h > clear_h)) {
        clear_menu_text(menu);
    }

    if (menu->title && fix_y >= 0 && fix_y <= NG_FIX_VISIBLE_BOTTOM) {
        NGTextPrint(NGFixLayoutXY((u8)fix_x, (u8)fix_y), menu->normal_pal, menu->title);
    }

    for (u8 i = 0; i < menu->item_count; i++) {
        s16 item_y = (s16)(fix_y + MENU_TEXT_OFFSET_Y + i);
        if (item_y >= 0 && item_y <= NG_FIX_VISIBLE_BOTTOM) {
            u8 item_len = menu_str_len(menu->items[i]);
            if (i == menu->selection && menu->blink_count > 0 && !menu->blink_on) {
                NGFixClear((u8)fix_x, (u8)item_y, item_len ? item_len : 1, 1);
            } else {
                u8 pal = (i == menu->selection && menu->item_selectable[i]) ? menu->selected_pal
                                                                            : menu->normal_pal;
                NGTextPrint(NGFixLayoutXY((u8)fix_x, (u8)item_y), pal, menu->items[i]);
            }
        }
    }

    menu->drawn_x = clear_x;
    menu->drawn_y = clear_y;
    menu->drawn_w = clear_w;
    menu->drawn_h = clear_h;
}

static u16 calc_panel_height_pixels(u8 item_count) {
    u8 text_fix_rows = MENU_TITLE_OFFSET_Y + MENU_TEXT_OFFSET_Y + item_count;
    u16 content_height_px = (u16)((text_fix_rows * 8) + 8);
    u16 min_height_px = (u16)(PANEL_MIN_ROWS * 16);
    if (content_height_px < min_height_px)
        content_height_px = min_height_px;
    return content_height_px;
}

/**
 * Create or update the panel graphic for the menu.
 */
static void setup_panel_graphic(NGMenu *menu) {
    if (menu->fix_mode || !menu->panel_asset || menu->panel_graphic) {
        return;
    }

    const NGVisualAsset *asset = menu->panel_asset;
    u16 height_px = calc_panel_height_pixels(menu->item_count);

    /* Create graphic with 9-slice mode (chained for 1-write X positioning) */
    NGGraphicConfig cfg = {.width = asset->width_pixels,
                           .height = height_px,
                           .tile_mode = NG_GRAPHIC_TILE_9SLICE,
                           .layer = NG_GRAPHIC_LAYER_UI,
                           .z_order = NG_MENU_Z_INDEX};
    menu->panel_graphic = NGGraphicCreate(&cfg);
    if (!menu->panel_graphic) {
        return;
    }

    /* Configure 9-slice borders */
    NGGraphicSet9SliceBorders(menu->panel_graphic, PANEL_TOP_ROWS * 16, PANEL_BOTTOM_ROWS * 16, 16,
                              16);

    /* Set source */
    NGGraphicSetSource(menu->panel_graphic, asset, asset->palette);

    menu->panel_height_pixels = (u8)height_px;
}

static void update_panel_position(NGMenu *menu, s16 screen_y) {
    if (!menu->panel_graphic)
        return;

    NGGraphicSetPosition(menu->panel_graphic, menu->viewport_x, screen_y);
}

static void show_panel_graphic(NGMenu *menu) {
    if (!menu->panel_graphic)
        return;

    NGGraphicSetVisible(menu->panel_graphic, 1);
}

static void hide_panel_graphic(NGMenu *menu) {
    if (!menu->panel_graphic)
        return;

    NGGraphicSetVisible(menu->panel_graphic, 0);
}

NGMenuHandle NGMenuCreate(NGArena *arena, const NGVisualAsset *panel_asset,
                          const NGVisualAsset *cursor_asset, u8 dim_amount) {
    if (!arena)
        return 0;

    u8 fix_mode = (!panel_asset || !cursor_asset) ? 1 : 0;

    NGMenu *menu = NG_ARENA_ALLOC(arena, NGMenu);
    if (!menu)
        return 0;

    menu->panel_asset = panel_asset;
    menu->cursor_asset = cursor_asset;
    menu->fix_mode = fix_mode;

    menu->panel_graphic = NULL;
    menu->panel_height_pixels = 0;

    if (!fix_mode) {
        menu->cursor_actor = NGActorCreate(cursor_asset);
        if (menu->cursor_actor == NG_ACTOR_INVALID) {
            return 0;
        }
        NGActorSetScreenSpace(menu->cursor_actor, 1);
        menu->viewport_x = (s16)((320 - panel_asset->width_pixels) / 2);
        menu->panel_pal = panel_asset->palette;
        menu->cursor_pal = cursor_asset->palette;
    } else {
        menu->cursor_actor = NG_ACTOR_INVALID;
        menu->viewport_x = 80;
        menu->panel_pal = 0;
        menu->cursor_pal = 0;
    }
    menu->viewport_y = 40;

    NGSpringInit(&menu->panel_y_spring, MENU_HIDDEN_OFFSET_FIX, NG_SPRING_BOUNCY_STIFFNESS,
                 NG_SPRING_BOUNCY_DAMPING);
    NGSpringInit(&menu->cursor_y_spring, FIX(0), NG_SPRING_SNAPPY_STIFFNESS,
                 NG_SPRING_SNAPPY_DAMPING);

    menu->title = 0;
    menu->item_count = 0;
    menu->selection = 0;
    menu->selection_lost = 0;
    menu->confirmed = 0;
    menu->cancelled = 0;
    menu->visible = 0;
    menu->showing = 0;
    menu->text_visible = 0;
    menu->text_dirty = 0;
    menu->drawn_x = 0;
    menu->drawn_y = 0;
    menu->drawn_w = 0;
    menu->drawn_h = 0;
    menu->blink_count = 0;
    menu->blink_timer = 0;
    menu->blink_on = 1;
    menu->bounce_phase = 0;

    menu->normal_pal = 0;
    menu->selected_pal = 0;

    menu->dim_amount = dim_amount;
    menu->dim_timer = 0;
    menu->use_hw_shadow = 0;
    menu->hw_shadow_active = 0;
    menu->player_mask = NG_MENU_PLAYER_BOTH;
    menu->dim_layer = NG_LIGHTING_INVALID;

    menu->sfx_move = 0xFF;
    menu->sfx_select = 0xFF;

    return menu;
}

NGMenuHandle NGMenuCreateFix(NGArena *arena, u8 dim_amount) {
    return NGMenuCreate(arena, NULL, NULL, dim_amount);
}

void NGMenuSetTitle(NGMenuHandle menu, const char *title) {
    if (!menu)
        return;
    menu->title = title;
    menu->text_dirty = 1;
}

void NGMenuSetPosition(NGMenuHandle menu, s16 viewport_x, s16 viewport_y) {
    if (!menu)
        return;
    menu->viewport_x = viewport_x;
    menu->viewport_y = viewport_y;
    menu->text_dirty = 1;
}

void NGMenuSetTextPalette(NGMenuHandle menu, u8 normal_pal, u8 selected_pal) {
    if (!menu)
        return;
    menu->normal_pal = normal_pal;
    menu->selected_pal = selected_pal;
    menu->text_dirty = 1;
}

u8 NGMenuAddItem(NGMenuHandle menu, const char *label) {
    if (!menu || menu->item_count >= NG_MENU_MAX_ITEMS)
        return 0xFF;

    u8 index = menu->item_count;
    menu->items[index] = label;
    menu->item_selectable[index] = 1; // Normal items are selectable
    menu->item_count++;
    menu->text_dirty = 1;

    return index;
}

u8 NGMenuAddSeparator(NGMenuHandle menu, const char *label) {
    if (!menu || menu->item_count >= NG_MENU_MAX_ITEMS)
        return 0xFF;

    u8 index = menu->item_count;
    menu->items[index] = label;
    menu->item_selectable[index] = 0; // Separators are not selectable
    menu->item_count++;
    menu->text_dirty = 1;

    return index;
}

void NGMenuClearItems(NGMenuHandle menu) {
    if (!menu)
        return;

    if (menu->text_visible) {
        clear_menu_text(menu);
        menu->text_visible = 0;
    }

    if (menu->panel_graphic) {
        NGGraphicDestroy(menu->panel_graphic);
        menu->panel_graphic = NULL;
    }

    menu->item_count = 0;
    menu->selection = 0;
    menu->selection_lost = 1;
    menu->blink_count = 0;
    menu->text_dirty = 1;
}

void NGMenuSetItemText(NGMenuHandle menu, u8 index, const char *label) {
    if (!menu || index >= menu->item_count)
        return;

    menu->items[index] = label;
    menu->text_dirty = 1;
}

void NGMenuSetSounds(NGMenuHandle menu, u8 move_sfx, u8 select_sfx) {
    if (!menu)
        return;
    menu->sfx_move = move_sfx;
    menu->sfx_select = select_sfx;
}

void NGMenuSetUseHardwareShadow(NGMenuHandle menu, u8 enabled) {
    if (!menu)
        return;
    menu->use_hw_shadow = enabled ? 1 : 0;
}

void NGMenuSetPlayerMask(NGMenuHandle menu, u8 player_mask) {
    if (!menu)
        return;
    menu->player_mask = player_mask ? player_mask : NG_MENU_PLAYER_1;
}

void NGMenuShow(NGMenuHandle menu) {
    if (!menu)
        return;

    menu->visible = 1;
    menu->confirmed = 0;
    menu->cancelled = 0;

    reset_selection(menu);

    /* Apply dimming (either zero-CPU hardware shadow or palette lighting fade) */
    if (menu->dim_amount > 0) {
        if (menu->use_hw_shadow) {
            NGPalSetShadow(1);
            menu->hw_shadow_active = 1;
        } else {
            /* There still is a layer if it was hidden a moment ago */
            if (menu->dim_layer == NG_LIGHTING_INVALID)
                menu->dim_layer = NGLightingPush(NG_LIGHTING_PRIORITY_OVERLAY);
            if (menu->dim_layer != NG_LIGHTING_INVALID) {
                fixed brightness =
                    (menu->dim_amount < 20) ? FIX_ONE - FIX(menu->dim_amount) / 20 : 0;
                NGLightingFadeBrightness(menu->dim_layer, brightness, MENU_DIM_FRAMES);
            }
        }
    }

    if (menu->fix_mode) {
        NGSpringSnap(&menu->panel_y_spring, FIX(menu->viewport_y));
        NGSpringSetTarget(&menu->panel_y_spring, FIX(menu->viewport_y));
        menu->showing = 1;
        menu->text_dirty = 1;
        return;
    }

    NGSpringSetTarget(&menu->panel_y_spring, FIX(menu->viewport_y));

    /* Create panel graphic if needed */
    setup_panel_graphic(menu);

    s16 panel_y = NGSpringGetInt(&menu->panel_y_spring);
    update_panel_position(menu, panel_y);
    show_panel_graphic(menu);

    s16 cursor_x = menu->viewport_x + MENU_TEXT_OFFSET_X * 8 + MENU_CURSOR_OFFSET_X;
    s16 cursor_y = panel_y + NGSpringGetInt(&menu->cursor_y_spring);
    NGActorAddToScene(menu->cursor_actor, FIX(cursor_x), FIX(cursor_y), NG_MENU_Z_INDEX + 1);

    /* Exempt the menu's palettes from lighting and queue them for VBlank commit */
    NGLightingExcludePalette(menu->panel_pal);
    NGLightingExcludePalette(menu->cursor_pal);
    if (menu->panel_asset && menu->panel_asset->palette_data) {
        NGPalQueueSet(menu->panel_pal, menu->panel_asset->palette_data);
    }
    if (menu->cursor_asset && menu->cursor_asset->palette_data) {
        NGPalQueueSet(menu->cursor_pal, menu->cursor_asset->palette_data);
    }

    menu->showing = 1;
    menu->text_dirty = 1;
}

void NGMenuHide(NGMenuHandle menu) {
    if (!menu)
        return;

    menu->visible = 0;

    if (menu->text_visible) {
        clear_menu_text(menu);
        menu->text_visible = 0;
    }

    if (menu->hw_shadow_active) {
        NGPalSetShadow(0);
        menu->hw_shadow_active = 0;
    }

    if (menu->dim_layer != NG_LIGHTING_INVALID) {
        NGLightingFadeBrightness(menu->dim_layer, FIX_ONE, MENU_DIM_FRAMES);
        menu->dim_timer = MENU_DIM_FRAMES + 1;
    }

    if (menu->fix_mode) {
        NGSpringSnap(&menu->panel_y_spring, MENU_HIDDEN_OFFSET_FIX);
        NGSpringSetTarget(&menu->panel_y_spring, MENU_HIDDEN_OFFSET_FIX);
        return;
    }

    NGSpringSetTarget(&menu->panel_y_spring, MENU_HIDDEN_OFFSET_FIX);
}

void NGMenuUpdate(NGMenuHandle menu) {
    if (!menu || (!menu->visible && !menu->showing))
        return;

    /* Rebuilt after NGMenuClearItems: recreate the panel at the new size */
    if (!menu->fix_mode && menu->showing && !menu->panel_graphic) {
        setup_panel_graphic(menu);
        update_panel_position(menu, NGSpringGetInt(&menu->panel_y_spring));
        show_panel_graphic(menu);
    }
    if (menu->selection_lost)
        reset_selection(menu);

    NGSpringUpdate(&menu->panel_y_spring);
    NGSpringUpdate(&menu->cursor_y_spring);

    /* Check if we can clean up after hiding */
    if (menu->dim_timer)
        menu->dim_timer--;
    u8 dim_done = (menu->dim_layer == NG_LIGHTING_INVALID) || menu->dim_timer == 0;
    if (!menu->visible && (menu->fix_mode || NGSpringSettled(&menu->panel_y_spring)) && dim_done) {
        if (menu->showing) {
            if (menu->dim_layer != NG_LIGHTING_INVALID) {
                NGLightingPop(menu->dim_layer);
                menu->dim_layer = NG_LIGHTING_INVALID;
            }
            if (!menu->fix_mode) {
                hide_panel_graphic(menu);
                NGActorRemoveFromScene(menu->cursor_actor);
            }
            menu->showing = 0;
        }
        return;
    }

    if (menu->visible) {
        if (menu->blink_count > 0) {
            menu->blink_timer--;
            if (menu->blink_timer == 0) {
                menu->blink_on = !menu->blink_on;
                menu->text_dirty = 1;
                if (menu->blink_on) {
                    menu->blink_count--;
                    if (menu->blink_count == 0) {
                        menu->confirmed = 1;
                    }
                }
                menu->blink_timer = MENU_BLINK_FRAMES;
            }
        } else {
            if (menu_input_pressed(menu, NG_BTN_UP)) {
                u8 prev = find_prev_selectable(menu, menu->selection);
                if (prev != menu->selection) {
                    menu->selection = prev;
                    s16 cursor_offset = get_item_y_offset(menu->selection) + MENU_CURSOR_OFFSET_Y;
                    NGSpringSetTarget(&menu->cursor_y_spring, FIX(cursor_offset));
                    menu->text_dirty = 1;
                    if (menu->sfx_move != 0xFF) {
                        NGSfxPlay(menu->sfx_move);
                    }
                }
            }
            if (menu_input_pressed(menu, NG_BTN_DOWN)) {
                u8 next = find_next_selectable(menu, menu->selection);
                if (next != menu->selection) {
                    menu->selection = next;
                    s16 cursor_offset = get_item_y_offset(menu->selection) + MENU_CURSOR_OFFSET_Y;
                    NGSpringSetTarget(&menu->cursor_y_spring, FIX(cursor_offset));
                    menu->text_dirty = 1;
                    if (menu->sfx_move != 0xFF) {
                        NGSfxPlay(menu->sfx_move);
                    }
                }
            }

            if (menu_input_pressed(menu, NG_BTN_A)) {
                menu->blink_count = MENU_BLINK_COUNT;
                menu->blink_timer = MENU_BLINK_FRAMES;
                menu->blink_on = 0;
                menu->text_dirty = 1;
                if (menu->sfx_select != 0xFF) {
                    NGSfxPlay(menu->sfx_select);
                }
            }

            if (menu_input_pressed(menu, NG_BTN_B)) {
                menu->cancelled = 1;
            }
        }
    }

    if (!menu->fix_mode) {
        s16 panel_y = NGSpringGetInt(&menu->panel_y_spring);
        if (menu->panel_graphic) {
            update_panel_position(menu, panel_y);
        }

        s16 cursor_x = menu->viewport_x + MENU_TEXT_OFFSET_X * 8 + MENU_CURSOR_OFFSET_X;
        s16 cursor_y = panel_y + NGSpringGetInt(&menu->cursor_y_spring);

        if (menu->visible && NGSpringSettled(&menu->cursor_y_spring) && menu->blink_count == 0) {
            menu->bounce_phase += CURSOR_BOUNCE_SPEED;
            if (menu->bounce_phase >= 128) {
                cursor_x += CURSOR_BOUNCE_AMPLITUDE;
            }
        }

        NGActorSetPos(menu->cursor_actor, FIX(cursor_x), FIX(cursor_y));
    }
}

u8 NGMenuNeedsDraw(NGMenuHandle menu) {
    if (!menu || !menu->showing)
        return 0;

    u8 panel_arrived = menu->visible && (menu->fix_mode || NGSpringSettled(&menu->panel_y_spring));

    if (panel_arrived && !menu->text_visible)
        return 1;
    if (menu->text_visible && menu->text_dirty)
        return 1;

    return 0;
}

void NGMenuDraw(NGMenuHandle menu) {
    if (!menu || !menu->showing)
        return;

    u8 panel_arrived = menu->visible && (menu->fix_mode || NGSpringSettled(&menu->panel_y_spring));

    if (panel_arrived && !menu->text_visible) {
        draw_menu_text(menu);
        menu->text_visible = 1;
        menu->text_dirty = 0;
    } else if (menu->text_visible && menu->text_dirty) {
        draw_menu_text(menu);
        menu->text_dirty = 0;
    }
}

u8 NGMenuIsVisible(NGMenuHandle menu) {
    if (!menu)
        return 0;
    return menu->showing;
}

u8 NGMenuIsAnimating(NGMenuHandle menu) {
    if (!menu)
        return 0;
    u8 lighting_animating = (menu->dim_layer != NG_LIGHTING_INVALID) && menu->dim_timer;
    u8 spring_moving = !menu->fix_mode && !NGSpringSettled(&menu->panel_y_spring);
    return spring_moving || lighting_animating;
}

u8 NGMenuGetSelection(NGMenuHandle menu) {
    if (!menu)
        return 0;
    return menu->selection;
}

void NGMenuSetSelection(NGMenuHandle menu, u8 index) {
    if (!menu || index >= menu->item_count || !menu->item_selectable[index])
        return;
    menu->selection = index;
    menu->selection_lost = 0;

    if (menu->visible) {
        s16 cursor_offset = get_item_y_offset(index) + MENU_CURSOR_OFFSET_Y;
        NGSpringSetTarget(&menu->cursor_y_spring, FIX(cursor_offset));
    }

    menu->text_dirty = 1;
}

u8 NGMenuConfirmed(NGMenuHandle menu) {
    if (!menu)
        return 0;
    u8 result = menu->confirmed;
    menu->confirmed = 0;
    return result;
}

u8 NGMenuCancelled(NGMenuHandle menu) {
    if (!menu)
        return 0;
    u8 result = menu->cancelled;
    menu->cancelled = 0;
    return result;
}

void NGMenuDestroy(NGMenuHandle menu) {
    if (!menu)
        return;

    if (menu->hw_shadow_active) {
        NGPalSetShadow(0);
        menu->hw_shadow_active = 0;
    }

    if (menu->dim_layer != NG_LIGHTING_INVALID) {
        NGLightingPop(menu->dim_layer);
        menu->dim_layer = NG_LIGHTING_INVALID;
    }

    if (!menu->fix_mode) {
        NGLightingIncludePalette(menu->panel_pal);
        NGLightingIncludePalette(menu->cursor_pal);
    }

    if (menu->text_visible) {
        clear_menu_text(menu);
    }

    if (menu->panel_graphic) {
        NGGraphicDestroy(menu->panel_graphic);
        menu->panel_graphic = NULL;
    }

    if (menu->cursor_actor != NG_ACTOR_INVALID) {
        NGActorDestroy(menu->cursor_actor);
    }
}
