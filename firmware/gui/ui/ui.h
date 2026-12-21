#pragma once
#include "lvgl.h"
#include <stdbool.h>

typedef enum { TAB_HOME, TAB_LIBRARY, TAB_FAVS, TAB_BT } ui_tab_t;

void ui_init(void);                 /* construye todo sobre la pantalla activa */
void ui_refresh(void);              /* relee el estado (model.h): llamar cada ~250 ms y tras cada cambio */
void ui_goto(ui_tab_t tab);
void ui_open_album(int album);
void ui_show_now_playing(bool show);
