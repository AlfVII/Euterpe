#pragma once
/* Bluetooth de la placa: las funciones bt_* de ui/model.h, hablando con el ESP32 por su UART (ver bt.c). */
void bt_init(void);                     /* despues de usb_bridge_start() */
void bt_poll(void);                     /* en cada vuelta del bucle principal */
#include <stdint.h>
#include <stdbool.h>
/* audio: el MP3 va al ESP32 por el mismo UART (protocolo en bt.c). Las tres devuelven false si ahora no se puede
 * (sin cascos, el ESP32 no contesta, el PC esta usando el puente o no cabe en la cola): se reintenta luego. */
bool bt_audio_ready(void);
bool bt_audio_cmd(const char *body);                    /* "N,<n>,<seg>,<suena>", "E", "A,<0|1>", "Q" */
bool bt_audio_data(const uint8_t *p, int n);            /* hasta 512 bytes del MP3 */
void audio_progress(int n, uint32_t limit, uint32_t pos_s, bool ended);   /* la llama bt.c al llegar $P (model_board.c) */
void bt_set_volume(int v);              /* 0-100: se lo manda al ESP32 (y otra vez cada vez que se conecta) */
