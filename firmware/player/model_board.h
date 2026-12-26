#pragma once
#include "ui/model.h"
void model_tick_1s(void);              /* bateria + avance de la cancion (sin audio todavia) */
void model_audio_poll(void);             /* en cada vuelta: manda el MP3 al ESP32 */
void model_stop(void);                   /* la microSD pasa al ordenador: dejar de leerla */
void model_library_changed(void);       /* tras volver a leer la microSD */
