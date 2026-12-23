#pragma once
#include "ui/model.h"
void model_tick_1s(void);              /* bateria + avance de la cancion (sin audio todavia) */
void model_library_changed(void);       /* tras volver a leer la microSD */
void player_set_volume(int v);           /* 0-100 (los botones de volumen) */
