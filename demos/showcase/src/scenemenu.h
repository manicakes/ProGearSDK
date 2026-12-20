/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file scenemenu.h
 * @brief Showcase pause menu with paged navigation to every registered screen.
 */

#ifndef DEMO_SCENEMENU_H
#define DEMO_SCENEMENU_H

#include <ng_types.h>
#include <ui.h>

#define NG_SCENE_MENU_MAX_ACTIONS 8
#define NG_SCENE_MENU_PAGE        6

typedef enum {
    NG_SCENE_MENU_NONE = 0,
    NG_SCENE_MENU_ACTION,
    NG_SCENE_MENU_SWITCH,
    NG_SCENE_MENU_CLOSED
} NGSceneMenuEventKind;

typedef struct {
    NGSceneMenuEventKind kind;
    u8 action;
    u8 scene;
} NGSceneMenuEvent;

typedef struct {
    NGMenuHandle menu;
    const char *title;
    const char *labels[NG_SCENE_MENU_MAX_ACTIONS];
    u8 actions[NG_SCENE_MENU_MAX_ACTIONS];
    u8 action_count;
    u8 page;
    u8 first;
} NGSceneMenu;

void NGSceneMenuInit(NGSceneMenu *sm, NGMenuHandle menu, const char *title);
void NGSceneMenuAddAction(NGSceneMenu *sm, u8 action, const char *label);
void NGSceneMenuBuild(NGSceneMenu *sm);
NGSceneMenuEvent NGSceneMenuUpdate(NGSceneMenu *sm);
void NGSceneMenuReset(NGSceneMenu *sm);

#endif /* DEMO_SCENEMENU_H */
