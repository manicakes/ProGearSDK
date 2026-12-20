/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "scenemenu.h"
#include <screen.h>

static const char *SEPARATOR = "--------";
static const char *LABEL_SCENES = "Scenes";
static const char *LABEL_MORE = "More Scenes";
static const char *LABEL_BACK = "Back";

static u8 page_scene_count(const NGSceneMenu *sm, u8 *out_has_more) {
    u8 total = NGScreenCount();
    u8 remaining = (sm->first < total) ? (u8)(total - sm->first) : 0;
    u8 shown = (remaining > NG_SCENE_MENU_PAGE) ? NG_SCENE_MENU_PAGE : remaining;
    if (out_has_more) {
        *out_has_more = (remaining > shown) ? 1 : 0;
    }
    return shown;
}

static void build_root(NGSceneMenu *sm) {
    NGMenuClearItems(sm->menu);
    NGMenuSetTitle(sm->menu, sm->title);

    for (u8 i = 0; i < sm->action_count; i++) {
        NGMenuAddItem(sm->menu, sm->labels[i]);
    }
    NGMenuAddSeparator(sm->menu, SEPARATOR);
    NGMenuAddItem(sm->menu, LABEL_SCENES);
}

static void build_scene_page(NGSceneMenu *sm) {
    NGMenuClearItems(sm->menu);
    NGMenuSetTitle(sm->menu, LABEL_SCENES);

    u8 has_more = 0;
    u8 shown = page_scene_count(sm, &has_more);

    for (u8 i = 0; i < shown; i++) {
        u8 id = NGScreenIdAt((u8)(sm->first + i));
        const char *name = NGScreenGetName(id);
        NGMenuAddItem(sm->menu, name ? name : "?");
    }

    NGMenuAddSeparator(sm->menu, SEPARATOR);
    if (has_more) {
        NGMenuAddItem(sm->menu, LABEL_MORE);
    }
    NGMenuAddItem(sm->menu, LABEL_BACK);
}

void NGSceneMenuInit(NGSceneMenu *sm, NGMenuHandle menu, const char *title) {
    if (!sm)
        return;
    sm->menu = menu;
    sm->title = title;
    sm->action_count = 0;
    sm->page = 0;
    sm->first = 0;
}

void NGSceneMenuAddAction(NGSceneMenu *sm, u8 action, const char *label) {
    if (!sm || sm->action_count >= NG_SCENE_MENU_MAX_ACTIONS)
        return;
    sm->labels[sm->action_count] = label;
    sm->actions[sm->action_count] = action;
    sm->action_count++;
}

void NGSceneMenuBuild(NGSceneMenu *sm) {
    if (!sm || !sm->menu)
        return;
    sm->page = 0;
    sm->first = 0;
    build_root(sm);
}

void NGSceneMenuReset(NGSceneMenu *sm) {
    if (!sm || !sm->menu)
        return;
    if (sm->page != 0) {
        sm->page = 0;
        sm->first = 0;
        build_root(sm);
    }
}

NGSceneMenuEvent NGSceneMenuUpdate(NGSceneMenu *sm) {
    NGSceneMenuEvent ev = {NG_SCENE_MENU_NONE, 0, NG_SCREEN_ID_NONE};
    if (!sm || !sm->menu)
        return ev;

    if (NGMenuCancelled(sm->menu)) {
        if (sm->page == 0) {
            ev.kind = NG_SCENE_MENU_CLOSED;
        } else {
            sm->page = 0;
            sm->first = 0;
            build_root(sm);
        }
        return ev;
    }

    if (!NGMenuConfirmed(sm->menu))
        return ev;

    u8 sel = NGMenuGetSelection(sm->menu);

    if (sm->page == 0) {
        if (sel < sm->action_count) {
            ev.kind = NG_SCENE_MENU_ACTION;
            ev.action = sm->actions[sel];
            return ev;
        }
        sm->page = 1;
        sm->first = 0;
        build_scene_page(sm);
        return ev;
    }

    u8 has_more = 0;
    u8 shown = page_scene_count(sm, &has_more);

    if (sel < shown) {
        ev.kind = NG_SCENE_MENU_SWITCH;
        ev.scene = NGScreenIdAt((u8)(sm->first + sel));
        return ev;
    }

    if (has_more && sel == (u8)(shown + 1)) {
        sm->first = (u8)(sm->first + shown);
        build_scene_page(sm);
        return ev;
    }

    sm->page = 0;
    sm->first = 0;
    build_root(sm);
    return ev;
}
