// SPDX-License-Identifier: MIT
//
// The list of apps. Their order here is their order in the View menu.

#include "desktop.h"

const App *const apps[] = {
    &app_drives, &app_notebook, &app_arcade, &app_listen, &app_time, &app_web, &app_poppol,
    &app_utilities, &app_calculator, &app_paint, &app_memos, &app_transfer, &app_camera,
    &app_trash, &app_settings, &app_about,
};
const int napps = sizeof(apps) / sizeof(apps[0]);

const App *app_find(const char *title)
{
    for (int i = 0; i < napps; i++)
        if (!strcmp(apps[i]->title, title)) return apps[i];
    return NULL;
}

void app_open(const App *a)
{
    if (a->open) a->open();
    else open_window(a->title);
}
